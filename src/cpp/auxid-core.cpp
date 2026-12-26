// auxid: trust-level 1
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

#include <source_location>

#if AUXID_FREESTANDING
#  include <auxid/freestanding.hpp>
#else
#  include <auxid_win32.hpp>

#  include <atomic>
#  include <bit>
#  include <cstdio>
#  include <cstdlib>
#  include <string_view>

#  if !AU_PLATFORM_WINDOWS
#    include <pthread.h>
#  endif
#endif

module auxid.core;

#if !AUXID_FREESTANDING
namespace au::detail
{
  auto this_thread_number() -> usize
  {
#  if AU_PLATFORM_WINDOWS
    // SAFETY: works on every thread.
    AU_UNSAFE return static_cast<usize>(::GetCurrentThreadId());
#  else
    // SAFETY: a pthread_t is a number or a pointer here, and never 0.
    AU_UNSAFE return std::bit_cast<usize>(::pthread_self());
#  endif
  }

  namespace
  {
#  if AU_PLATFORM_WINDOWS
    // Splits on UTF-8 boundaries so a code point never straddles two chunks; a
    // chunk of N bytes never needs more than N UTF-16 units.
    auto write_console(void *console, std::string_view text) noexcept -> bool
    {
      constexpr usize chunk_size = 1024;
      wchar_t wide[chunk_size] = {};

      while (!text.empty())
      {
        usize n = text.size() < chunk_size ? text.size() : chunk_size;
        if (n < text.size())
        {
          usize cut = n;
          while (cut > n - 4 && (static_cast<unsigned char>(text[cut]) & 0xC0) == 0x80)
            --cut;
          if ((static_cast<unsigned char>(text[cut]) & 0xC0) != 0x80)
            n = cut;
        }

        // SAFETY: n <= text.size(), and n bytes never need more than the chunk_size units in wide.
        AU_UNSAFE const int units = ::MultiByteToWideChar(win32::CP_UTF8_, 0, text.data(), static_cast<int>(n), wide,
                                                          static_cast<int>(chunk_size));
        const wchar_t *at = wide;
        unsigned long left = units > 0 ? static_cast<unsigned long>(units) : 0;
        while (left > 0)
        {
          unsigned long written = 0;
          // SAFETY: `at` has `left` converted units behind it.
          AU_UNSAFE const int done = ::WriteConsoleW(console, at, left, &written, nullptr);
          if (done == 0 || written == 0)
            return false;
          // SAFETY: written <= left, so `at` stays inside wide or one past the converted units.
          AU_UNSAFE at += written;
          left -= written;
        }
        text.remove_prefix(n);
      }
      return true;
    }
#  endif

    // SAFETY: the two callers below pass stdout or stderr, which stay open.
    AU_UNSAFE auto write_text(std::FILE *stream, std::string_view text) noexcept -> bool
    {
#  if AU_PLATFORM_WINDOWS
      const int fd = ::_fileno(stream);
      if (fd >= 0)
      {
        // The CRT returns a HANDLE as an integer; it is only ever passed back to the OS.
        void *handle = reinterpret_cast<void *>(::_get_osfhandle(fd));
        unsigned long mode = 0;
        // The OS rejects a handle that is no console; mode is written only on success.
        const int is_console = ::GetConsoleMode(handle, &mode);
        if (is_console != 0)
        {
          std::fflush(stream);
          return write_console(handle, text);
        }
      }
#  endif
      return std::fwrite(text.data(), 1, text.size(), stream) == text.size();
    }
  } // namespace

  AUXID_API auto write_stdout(std::string_view text) noexcept -> bool
  {
    // SAFETY: the C library's stream, which locks itself.
    AU_UNSAFE return write_text(stdout, text);
  }

  AUXID_API auto write_stderr(std::string_view text) noexcept -> bool
  {
    // SAFETY: the C library's stream, which locks itself.
    AU_UNSAFE return write_text(stderr, text);
  }
} // namespace au::detail

#endif

namespace au
{
#if AUXID_FREESTANDING
  // libauxid-core: the environment decides what a panic does (docs/FREESTANDING.md).
  [[noreturn]] AUXID_API auto panic_handler(const char *msg, const char *file, u32 line) -> void
  {
    // SAFETY: both strings are null-terminated, which every panic entry point requires.
    AU_UNSAFE ::auxid_panic(msg, file, line);
  }
#elif !defined(AUXID_DISABLE_DEFAULT_PANIC_HANDLER)
  // SAFETY: starts as null, and only holds what set_panic_hook gets.
  AU_UNSAFE static std::atomic<PanicHook> s_panic_hook{nullptr};

  AUXID_API auto set_panic_hook(PanicHook hook) -> void
  {
    // SAFETY: a function stays where it is, and null is allowed.
    AU_UNSAFE s_panic_hook.store(hook);
  }

  [[noreturn]] AUXID_API auto panic_handler(const char *msg, const char *file, u32 line) -> void
  {
    // Taken out first, so that a panic inside the hook does not call it again.
    // SAFETY: the atomic holds null or a function.
    AU_UNSAFE const PanicHook hook = s_panic_hook.exchange(nullptr);
    if (hook != nullptr)
      hook(msg, file, line);

    char buffer[1024] = {};
    // SAFETY: bounded by sizeof(buffer), and the format matches. file and msg are null-terminated, which every
    // panic entry point requires.
    AU_UNSAFE const int length =
        std::snprintf(buffer, sizeof(buffer), "[PANIC]: (%s:%lu): %s\n", file, static_cast<unsigned long>(line), msg);
    if (length > 0 && static_cast<usize>(length) < sizeof(buffer))
    {
      // SAFETY: snprintf wrote length chars, which was checked to be less than the buffer.
      AU_UNSAFE detail::write_stderr(std::string_view(buffer, static_cast<usize>(length)));
    }
    else
    {
      char line_text[32] = {};
      // SAFETY: bounded by sizeof(line_text), which fits any u32, and the format matches.
      AU_UNSAFE const int digits =
          std::snprintf(line_text, sizeof(line_text), ":%lu): ", static_cast<unsigned long>(line));
      detail::write_stderr("[PANIC]: (");
      // SAFETY: file and msg are null-terminated, and snprintf wrote digits chars.
      AU_UNSAFE
      {
        detail::write_stderr(file);
        detail::write_stderr(std::string_view(line_text, static_cast<usize>(digits)));
        detail::write_stderr(msg);
      }
      detail::write_stderr("\n");
    }
#  if AU_PLATFORM_WINDOWS
    // A debug build would open a window, and wait until somebody closes it.
    // SAFETY: only changes what std::abort() below does.
    AU_UNSAFE ::_set_abort_behavior(0, _WRITE_ABORT_MSG);
#  endif
    std::abort();
  }
#endif

  [[noreturn]] AUXID_API auto panic_at(const char *msg, const char *file, u32 line) -> void
  {
    panic_handler(msg, file, line);
    compiler::trap();
  }

  [[noreturn]] AUXID_API auto panic(const char *msg, std::source_location loc) -> void
  {
    panic_at(msg, loc.file_name(), loc.line());
  }
} // namespace au
