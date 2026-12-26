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

#include <cerrno>
#include <cstdio>
// Textual <filesystem>, like in auxid-env.cpp.
#include <filesystem>
#include <string_view>
#include <system_error>
#include <utility>

module auxid.fs;

import auxid.memory;
import auxid.containers;

namespace au::filesystem
{
  namespace
  {
    // Closes its file at the end.
    class File
    {
  public:
      File(const Path &path, AU_NULL_TERMINATED const char *mode)
      {
        // The system would stop reading there, and open another file.
        if (path.native().find(Path::value_type{}) != Path::string_type::npos)
        {
          // SAFETY: errno belongs to this thread.
          AU_UNSAFE errno = EINVAL;
          return;
        }
#if AU_PLATFORM_WINDOWS
        // The modes used here have at most 2 chars, all of them ASCII.
        wchar_t wide[4] = {};
        const StringView narrow(mode);
        for (usize i = 0; i < narrow.size() && i < 3; ++i)
          wide[i] = static_cast<wchar_t>(narrow[i]);
        // SAFETY: both texts are null-terminated.
        AU_UNSAFE m_file = ::_wfopen(path.c_str(), wide);
#else
        // SAFETY: both texts are null-terminated.
        AU_UNSAFE m_file = std::fopen(path.c_str(), mode);
#endif
      }

      File(const File &) = delete;
      auto operator=(const File &) -> File & = delete;

      ~File()
      {
        close();
      }

      [[nodiscard]] auto is_open() const -> bool
      {
        return m_file != nullptr;
      }

      // How many bytes were read. Fewer than asked for at the end, or after an error.
      [[nodiscard]] auto read(Span<char> to) -> usize
      {
        // SAFETY: the file is open while m_file is set, and writes at most to.size() bytes.
        AU_UNSAFE return m_file ? std::fread(to.data(), 1, to.size(), m_file) : 0;
      }

      [[nodiscard]] auto failed() const -> bool
      {
        // SAFETY: the file is open while m_file is set.
        AU_UNSAFE return !m_file || std::ferror(m_file) != 0;
      }

      [[nodiscard]] auto write(StringView data) -> bool
      {
        // SAFETY: the file is open while m_file is set, and data has that many bytes.
        AU_UNSAFE return m_file && std::fwrite(data.data(), 1, data.size(), m_file) == data.size();
      }

      // False if something that was written did not reach the system.
      // SAFETY: the file is open, and nobody has it after this.
      AU_UNSAFE auto close() -> bool
      {
        std::FILE *file = std::exchange(m_file, nullptr);
        return !file || std::fclose(file) == 0;
      }

  private:
      // SAFETY: only this object has it, and the destructor closes it.
      AU_UNSAFE std::FILE *m_file = nullptr;
    };

    // Before anything else that could change errno.
    [[nodiscard]] auto last_error(StringView what, StringView path) -> Unexpected<Error>
    {
      // SAFETY: errno belongs to this thread.
      AU_UNSAFE const int code = errno;
      // SAFETY: the category exists until the program ends.
      AU_UNSAFE const std::error_code reason(code, std::generic_category());
      return fail(Error(ErrorDomain::Fs, code, String::format("{} {}: {}", what, path, reason.message())));
    }

    [[nodiscard]] auto name_of(const Path &p) -> String
    {
#if AU_PLATFORM_WINDOWS
      const std::u8string text = p.u8string();
      // SAFETY: UTF-8 in both, and a char may look at any bytes.
      AU_UNSAFE return String(reinterpret_cast<const char *>(text.data()), text.size());
#else
      // SAFETY: the chars and the length of one string.
      AU_UNSAFE return String(p.native().data(), p.native().size());
#endif
    }

    [[nodiscard]] auto put(const Path &p, StringView data, AU_NULL_TERMINATED const char *mode, StringView what)
        -> Result<void>
    {
      File file(p, mode);
      const bool written = file.is_open() && file.write(data);
      if (!written || !file.close())
        return last_error(what, name_of(p));
      return {};
    }

    // Other programs that this one starts must not get the file. Windows does that by itself.
#if AU_PLATFORM_WINDOWS
    constexpr const char *K_READ = "rb";
    constexpr const char *K_WRITE = "wb";
    constexpr const char *K_APPEND = "ab";
#else
    constexpr const char *K_READ = "rbe";
    constexpr const char *K_WRITE = "wbe";
    constexpr const char *K_APPEND = "abe";
#endif
  } // namespace

  AUXID_API auto make_path(StringView text) -> Path
  {
#if AU_PLATFORM_WINDOWS
    if (text.empty())
      return {};
    if (text.size() > win32::MAX_TEXT_)
      panic("text of more than 2 GB passed to the OS");
    const int length = static_cast<int>(text.size());
    // SAFETY: reads the bytes of text and only counts.
    AU_UNSAFE const int needed = ::MultiByteToWideChar(win32::CP_UTF8_, 0, text.data(), length, nullptr, 0);
    if (needed <= 0)
      return {};
    Vec<wchar_t> wide(static_cast<usize>(needed));
    // SAFETY: the same input, written to the `needed` units just allocated.
    AU_UNSAFE ::MultiByteToWideChar(win32::CP_UTF8_, 0, text.data(), length, wide.data(), needed);
    // SAFETY: the units and the length of one Vec.
    AU_UNSAFE return Path(std::wstring_view(wide.data(), wide.size()));
#else
    // POSIX paths ARE bytes; plain chars pass through untranslated. (Also
    // sidesteps a Homebrew LLVM 22.1.8 codegen crash in the char8_t
    // conversion machinery observed on macOS CI.)
    // SAFETY: the chars and the length of one view.
    AU_UNSAFE return Path(std::string_view(text.data(), text.size()));
#endif
  }

  AUXID_API auto read_file(const Path &p, usize limit) -> Result<String>
  {
    File file(p, K_READ);
    if (!file.is_open())
      return last_error("cannot read", name_of(p));
    String out;
    Vec<char> chunk(usize{64} * 1024);
    for (;;)
    {
      const usize got = file.read(chunk);
      // SAFETY: read() has written that many chars.
      AU_UNSAFE const StringView part(chunk.data(), got);
      if (part.size() > limit - out.size())
        return fail(Error::with_status(Status::LimitExceeded,
                                       String::format("cannot read {}: it is larger than its limit", name_of(p))));
      out.append(part);
      if (got < chunk.size())
        break;
    }
    if (file.failed())
      return last_error("cannot read", name_of(p));
    return out;
  }

  AUXID_API auto read_file(StringView path, usize limit) -> Result<String>
  {
    return read_file(make_path(path), limit);
  }

  AUXID_API auto write_file(const Path &p, StringView data) -> Result<void>
  {
    return put(p, data, K_WRITE, "cannot write");
  }

  AUXID_API auto write_file(StringView path, StringView data) -> Result<void>
  {
    return write_file(make_path(path), data);
  }

  AUXID_API auto append_file(const Path &p, StringView data) -> Result<void>
  {
    return put(p, data, K_APPEND, "cannot write");
  }

  AUXID_API auto append_file(StringView path, StringView data) -> Result<void>
  {
    return append_file(make_path(path), data);
  }
} // namespace au::filesystem
