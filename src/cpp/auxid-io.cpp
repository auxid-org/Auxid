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
#include <auxid_win32.hpp>

#include <array>
#include <cerrno>
#include <cstdio>
#include <string_view>
#include <utility>

module auxid.io;

import auxid.memory;

namespace au::io
{
  namespace
  {
#if AU_PLATFORM_WINDOWS
    AU_TRUSTED("The C library's streams stay open, and this only changes how it treats line breaks")

    [[nodiscard]] auto streams_to_bytes() -> bool
    {
      for (std::FILE *stream : {stdin, stdout, stderr})
      {
        const int fd = ::_fileno(stream); // Negative in a program without a console.
        if (fd >= 0 && ::_setmode(fd, 0x8000 /* _O_BINARY */) == -1)
          return false;
      }
      return true;
    }

    // The console that standard input reads from, or null if it is a file or a pipe.
    [[nodiscard]] auto input_console() -> void *
    {
      // SAFETY: the C library's stream, which stays open.
      AU_UNSAFE const int fd = ::_fileno(stdin);
      if (fd < 0)
        return nullptr;
      // SAFETY: the CRT returns a HANDLE as an integer; it is only ever passed back to the OS.
      AU_UNSAFE void *handle = reinterpret_cast<void *>(::_get_osfhandle(fd));
      unsigned long mode = 0;
      // SAFETY: the OS rejects a handle that is no console; mode is written only on success.
      AU_UNSAFE const int is_console = ::GetConsoleMode(handle, &mode);
      return is_console != 0 ? handle : nullptr;
    }

    // One line with its line break. Empty: the end of the input (Ctrl+Z at the start of a line).
    [[nodiscard]] auto read_console_line(void *console, usize limit) -> Result<String>
    {
      constexpr unsigned long chunk_size = 256;
      Vec<wchar_t> line;
      for (;;)
      {
        std::array<wchar_t, chunk_size> chunk = {};
        unsigned long got = 0;
        // SAFETY: writes at most chunk_size units into chunk.
        AU_UNSAFE const int done = ::ReadConsoleW(console, chunk.data(), chunk_size, &got, nullptr);
        if (done == 0)
          return fail(Error::os_last().ctx("io: reading from the console"));
        for (unsigned long i = 0; i < got && i < chunk_size; ++i)
          line.push_back(chunk[i]);
        if (got == 0 || line.empty() || line[0] == L'\x1a')
          break;
        // One unit is at least one byte of UTF-8. The conversion below takes less than 2 GB.
        if (line.size() > limit || line.size() > win32::MAX_TEXT_)
          return fail("io: the input is longer than its limit");
        if (line[line.size() - 1] == L'\n')
          break;
      }
      if (line.empty() || line[0] == L'\x1a')
        return String();

      const int units = static_cast<int>(line.size());
      // SAFETY: reads the units of line and only counts.
      AU_UNSAFE const int needed =
          ::WideCharToMultiByte(win32::CP_UTF8_, 0, line.data(), units, nullptr, 0, nullptr, nullptr);
      if (needed <= 0)
        return fail(Error::os_last().ctx("io: reading from the console"));
      Vec<char> utf8(static_cast<usize>(needed));
      // SAFETY: the same input, written to the `needed` bytes just allocated.
      AU_UNSAFE ::WideCharToMultiByte(win32::CP_UTF8_, 0, line.data(), units, utf8.data(), needed, nullptr, nullptr);
      // SAFETY: the bytes and the length of one vector.
      AU_UNSAFE return String(utf8.data(), utf8.size());
    }
#endif

    // The next byte of standard input, or EOF at its end.
    [[nodiscard]] auto next_byte() -> Result<int>
    {
      for (;;)
      {
        // SAFETY: the C library's stream, which locks itself.
        AU_UNSAFE const int c = std::getc(stdin);
        if (c != EOF)
          return c;
        // SAFETY: as above.
        AU_UNSAFE const bool failed = std::ferror(stdin) != 0;
        if (!failed)
          return EOF;
        // SAFETY: errno belongs to this thread.
        AU_UNSAFE const bool interrupted = errno == EINTR;
        Error err = Error::os_last();
        // SAFETY: as above.
        AU_UNSAFE std::clearerr(stdin);
        if (!interrupted)
          return fail(std::move(err).ctx("io: reading standard input"));
      }
    }

    auto remove_line_break(String &line) -> void
    {
      if (StringView(line).ends_with("\n"))
        line.pop_back();
      if (StringView(line).ends_with("\r"))
        line.pop_back();
    }
  } // namespace

  AUXID_API auto print(StringView text) -> Result<void>
  {
    // SAFETY: the chars and the length of one view.
    AU_UNSAFE const bool done = detail::write_stdout(std::string_view(text.data(), text.size()));
    if (!done)
      return fail(Error::os_last().ctx("io::print"));
    return {};
  }

  AUXID_API auto print_error(StringView text) -> Result<void>
  {
    // SAFETY: the chars and the length of one view.
    AU_UNSAFE const bool done = detail::write_stderr(std::string_view(text.data(), text.size()));
    if (!done)
      return fail(Error::os_last().ctx("io::print_error"));
    return {};
  }

  AUXID_API auto use_bytes() -> Result<void>
  {
    AU_TRY_DISCARD(flush());
#if AU_PLATFORM_WINDOWS
    if (!streams_to_bytes())
      return fail(Error::os_last().ctx("io::use_bytes"));
#endif
    return {};
  }

  AUXID_API auto flush() -> Result<void>
  {
    // SAFETY: the C library's streams, which lock themselves.
    AU_UNSAFE const bool out = std::fflush(stdout) == 0;
    // SAFETY: as above.
    AU_UNSAFE const bool err = std::fflush(stderr) == 0;
    if (!out || !err)
      return fail(Error::os_last().ctx("io::flush"));
    return {};
  }

  AUXID_API auto read_line(usize limit) -> Result<Option<String>>
  {
    String line;
#if AU_PLATFORM_WINDOWS
    if (void *console = input_console(); console != nullptr)
    {
      line = AU_TRY(read_console_line(console, limit));
      if (line.empty())
        return Option<String>();
      remove_line_break(line);
      if (line.size() > limit)
        return fail("io: the input is longer than its limit");
      return Option<String>(std::move(line));
    }
#endif
    for (;;)
    {
      const int c = AU_TRY(next_byte());
      if (c == EOF)
      {
        if (line.empty())
          return Option<String>();
        break;
      }
      if (c == '\n')
      {
        remove_line_break(line);
        break;
      }
      if (line.size() >= limit)
      {
        // The byte belongs to the rest, which stays unread. One byte can always be given back.
        // SAFETY: the C library's stream, which locks itself.
        AU_UNSAFE std::ungetc(c, stdin);
        return fail("io: the input is longer than its limit");
      }
      line.push_back(static_cast<char>(c));
    }
    return Option<String>(std::move(line));
  }

  AUXID_API auto read_all(usize limit) -> Result<String>
  {
    String text;
#if AU_PLATFORM_WINDOWS
    if (void *console = input_console(); console != nullptr)
    {
      for (;;)
      {
        const String line = AU_TRY(read_console_line(console, limit));
        if (line.empty())
          return text;
        if (line.size() > limit - text.size())
          return fail("io: the input is longer than its limit");
        text.append(line);
      }
    }
#endif
    for (;;)
    {
      const int c = AU_TRY(next_byte());
      if (c == EOF)
        return text;
      if (text.size() >= limit)
        return fail("io: the input is longer than its limit");
      text.push_back(static_cast<char>(c));
    }
  }
} // namespace au::io
