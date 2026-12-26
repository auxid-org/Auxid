// Auxid: The Rigid C++ Platform.
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// SPDX-License-Identifier: Apache-2.0 OR MIT
// This source code is licensed under the Apache License, Version 2.0, or the MIT License, at your option.
// Copies of both licenses are in the LICENSE-APACHE and LICENSE-MIT files at the root of this project.

module;

#include <auxid/macros.hpp>

#if AUXID_FREESTANDING
#  include <auxid/freestanding.hpp>
#else
#  include <auxid_win32.hpp>

#  include <atomic>
#  include <bit>
#  include <cerrno>
#  include <random>
#endif

module auxid.containers;

namespace au
{
  namespace
  {
    // What the numbers of the system have in common. Most of them only say that something went wrong.
    [[nodiscard]] auto status_of_system(i32 code) -> Status
    {
#if AUXID_FREESTANDING
      static_cast<void>(code);
#elif AU_PLATFORM_WINDOWS
      switch (static_cast<unsigned long>(code))
      {
      case win32::ERROR_FILE_NOT_FOUND_:
      case win32::ERROR_PATH_NOT_FOUND_:
      case win32::ERROR_MOD_NOT_FOUND_:
      case win32::ERROR_PROC_NOT_FOUND_:
        return Status::NotFound;
      case win32::ERROR_ACCESS_DENIED_:
        return Status::PermissionDenied;
      case win32::ERROR_FILE_EXISTS_:
      case win32::ERROR_ALREADY_EXISTS_:
        return Status::AlreadyExists;
      case win32::ERROR_NOT_ENOUGH_MEMORY_:
      case win32::ERROR_OUTOFMEMORY_:
        return Status::OutOfMemory;
      case win32::ERROR_INVALID_PARAMETER_:
        return Status::InvalidArgument;
      case win32::WAIT_TIMEOUT_:
      case win32::ERROR_TIMEOUT_:
        return Status::Timeout;
      case win32::ERROR_BROKEN_PIPE_:
      case win32::ERROR_NO_DATA_:
        return Status::Closed;
      case win32::ERROR_NOT_SUPPORTED_:
        return Status::Unsupported;
      default:
        break;
      }
#else
      switch (code)
      {
      case ENOENT:
        return Status::NotFound;
      case EACCES:
      case EPERM:
        return Status::PermissionDenied;
      case EEXIST:
        return Status::AlreadyExists;
      case ENOMEM:
        return Status::OutOfMemory;
      case EINVAL:
        return Status::InvalidArgument;
      case ETIMEDOUT:
        return Status::Timeout;
      case EPIPE:
      case ECONNRESET:
        return Status::Closed;
      case ENOTSUP:
        return Status::Unsupported;
      default:
        break;
      }
#endif
      return Status::IoError;
    }
  } // namespace

  auto Error::status() const -> Status
  {
    switch (domain)
    {
    case ErrorDomain::Status:
      return code == 0 ? Status::Failed : static_cast<Status>(code);
    case ErrorDomain::Os:
    case ErrorDomain::Fs:
    case ErrorDomain::Net:
      return status_of_system(code);
    case ErrorDomain::Parse:
      return Status::ParseError;
    case ErrorDomain::Memory:
      return Status::OutOfMemory;
    case ErrorDomain::Arithmetic:
      return Status::LimitExceeded;
    case ErrorDomain::Generic:
    case ErrorDomain::App:
      break;
    }
    return Status::Failed;
  }
} // namespace au

#if !AUXID_FREESTANDING
namespace au
{
  auto Error::os_last() -> Error
  {
#  if AU_PLATFORM_WINDOWS
    // SAFETY: only reads the last error of this thread.
    AU_UNSAFE return Error(ErrorDomain::Os, static_cast<i32>(::GetLastError()));
#  else
    // SAFETY: errno is this thread's own.
    AU_UNSAFE return Error(ErrorDomain::Os, errno);
#  endif
  }
} // namespace au
#endif

namespace au::containers::detail
{
#if AUXID_FREESTANDING
  [[nodiscard]] auto random_seed_64() noexcept -> u64
  {
    // SAFETY: takes nothing and returns a number.
    AU_UNSAFE return ::auxid_random_seed();
  }
#else
  namespace
  {
    // xoshiro256++ by David Blackman and Sebastiano Vigna, which they gave to the public domain.
    // It is small on purpose: a library that is loaded at run time on Linux has about 1.6 KB for the
    // thread-local memory of everything in it, and std::mt19937_64 alone takes 2.5 KB.
    class ThreadRng
    {
  public:
      // SAFETY: only takes random numbers, in whatever order, and the salt is atomic.
      AU_UNSAFE ThreadRng() noexcept
      {
        static std::atomic<u64> g_salt{0x9E3779B97F4A7C15ULL};

        std::random_device rd;
        for (u64 &word : m_state)
        {
          const u64 bits = (static_cast<u64>(rd()) << 32) ^ static_cast<u64>(rd());
          const u64 salt = g_salt.fetch_add(0xBF58476D1CE4E5B9ULL, std::memory_order_relaxed);
          // The salt keeps threads apart even where random_device always gives the same numbers.
          // The lowest bit is set because a state of only zeros would stay zero.
          word = wymix(bits ^ salt, salt ^ 0x94D049BB133111EBULL) | 1;
        }
      }

      [[nodiscard]] auto next() noexcept -> u64
      {
        auto &s = m_state;
        const u64 result = std::rotl(s[0] + s[3], 23) + s[0];
        const u64 shifted = s[1] << 17;
        s[2] ^= s[0];
        s[3] ^= s[1];
        s[1] ^= s[2];
        s[0] ^= s[3];
        s[2] ^= shifted;
        s[3] = std::rotl(s[3], 45);
        return result;
      }

  private:
      u64 m_state[4];
    };

    static_assert(sizeof(ThreadRng) == 32);
  } // namespace

  // SAFETY: each thread has its own generator.
  AU_UNSAFE [[nodiscard]] auto random_seed_64() noexcept -> u64
  {
    thread_local ThreadRng rng;
    return rng.next();
  }
#endif
} // namespace au::containers::detail
