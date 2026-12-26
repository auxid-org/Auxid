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
  // SAFETY: the salt is atomic, and each thread has its own generator.
  AU_UNSAFE [[nodiscard]] auto random_seed_64() noexcept -> u64
  {
    static std::atomic<u64> g_salt{0x9E3779B97F4A7C15ULL};

    struct ThreadRng
    {
      std::mt19937_64 engine;

      // SAFETY: only takes random numbers, in whatever order, and the salt is atomic.
      AU_UNSAFE ThreadRng() noexcept
      {
        std::random_device rd;
        const u64 a = (static_cast<u64>(rd()) << 32) ^ static_cast<u64>(rd());
        const u64 b = (static_cast<u64>(rd()) << 32) ^ static_cast<u64>(rd());
        const u64 salt = g_salt.fetch_add(0xBF58476D1CE4E5B9ULL, std::memory_order_relaxed);
        engine.seed(wymix(a ^ salt, b ^ 0x94D049BB133111EBULL));
      }
    };

    thread_local ThreadRng rng;
    return rng.engine();
  }
#endif
} // namespace au::containers::detail
