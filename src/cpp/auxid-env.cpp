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
#include <cstdlib>
// Textual <filesystem>: this TU does Path codegen; relying only on the
// module-imported declarations ICEs Homebrew LLVM 22.1.8 on macOS
// (crash emitting std::__libcpp_allocate for module-reachable decls).
#include <filesystem>
#include <string_view>
#include <utility>

#if !AU_PLATFORM_WINDOWS
#  include <unistd.h>
#  if defined(AU_PLATFORM_APPLE)
#    include <crt_externs.h>
#    include <mach-o/dyld.h>
#  endif
#endif

module auxid.env;

import auxid.memory;
import auxid.containers;

namespace au::env
{
  namespace
  {
#if AU_PLATFORM_WINDOWS

    [[nodiscard]] auto utf8_to_wide(StringView utf8) -> Vec<wchar_t>
    {
      if (utf8.size() > win32::MAX_TEXT_)
        panic("text of more than 2 GB passed to the OS");
      Vec<wchar_t> wide;
      if (!utf8.empty())
      {
        // SAFETY: reads utf8.size() bytes and only counts.
        AU_UNSAFE const int needed =
            ::MultiByteToWideChar(win32::CP_UTF8_, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
        if (needed > 0)
        {
          wide.resize(static_cast<usize>(needed));
          // SAFETY: the same input, written to the `needed` units just allocated.
          AU_UNSAFE ::MultiByteToWideChar(win32::CP_UTF8_, 0, utf8.data(), static_cast<int>(utf8.size()), wide.data(),
                                          needed);
        }
      }
      wide.push_back(L'\0');
      return wide;
    }

    [[nodiscard]] auto wide_to_utf8(const wchar_t *wide, usize wide_len) -> String
    {
      if (wide_len == 0)
        return String();
      // SAFETY: the caller passes wide_len readable units; this call only counts.
      AU_UNSAFE const int needed =
          ::WideCharToMultiByte(win32::CP_UTF8_, 0, wide, static_cast<int>(wide_len), nullptr, 0, nullptr, nullptr);
      if (needed <= 0)
        return String();
      Vec<char> utf8(static_cast<usize>(needed));
      // SAFETY: the same input, written to the `needed` bytes just allocated.
      AU_UNSAFE ::WideCharToMultiByte(win32::CP_UTF8_, 0, wide, static_cast<int>(wide_len), utf8.data(), needed,
                                      nullptr, nullptr);
      return String(utf8.data(), utf8.size());
    }

#endif

    [[nodiscard]] auto path_from_utf8(StringView sv) -> filesystem::Path
    {
#if AU_PLATFORM_WINDOWS
      const Vec<wchar_t> wide = utf8_to_wide(sv);
      return filesystem::Path(std::wstring_view(wide.data(), wide.size() - 1)); // without the terminator
#else
      // POSIX paths ARE bytes; plain chars pass through untranslated. (Also
      // sidesteps a Homebrew LLVM 22.1.8 codegen crash in the char8_t
      // conversion machinery observed on macOS CI.)
      // SAFETY: the chars and the length of one view.
      AU_UNSAFE return filesystem::Path(std::string_view(sv.data(), sv.size()));
#endif
    }
  } // namespace

#if AU_PLATFORM_WINDOWS

  AUXID_API auto find(StringView name) -> Option<String>
  {
    const Vec<wchar_t> wname = utf8_to_wide(name);

    // SAFETY: utf8_to_wide null-terminates; a null buffer of size 0 asks for the size.
    AU_UNSAFE unsigned long size = ::GetEnvironmentVariableW(wname.data(), nullptr, 0);
    if (size == 0)
      return {}; // includes ERROR_ENVVAR_NOT_FOUND

    // size includes the terminator on the query call. Loop in case the value
    // changes between the two calls.
    for (int attempt = 0; attempt < 4; attempt++)
    {
      Vec<wchar_t> buffer(static_cast<usize>(size));
      // SAFETY: buffer holds exactly `size` units.
      AU_UNSAFE const unsigned long written = ::GetEnvironmentVariableW(wname.data(), buffer.data(), size);
      if (written == 0)
        return {};
      if (written < size)
        return wide_to_utf8(buffer.data(), static_cast<usize>(written));
      size = written + 1;
    }
    return {};
  }

  AUXID_API auto set(StringView name, StringView value) -> Result<void>
  {
    const Vec<wchar_t> wname = utf8_to_wide(name);
    const Vec<wchar_t> wvalue = utf8_to_wide(value);
    // SAFETY: utf8_to_wide null-terminates, and both buffers outlive the call.
    AU_UNSAFE const int done = ::SetEnvironmentVariableW(wname.data(), wvalue.data());
    if (done == 0)
      return fail(std::move(Error::os_last()).ctx("env::set"));
    return {};
  }

  AUXID_API auto arguments() -> Result<Vec<String>>
  {
    // SAFETY: returns the null-terminated command line, which nothing changes while the program runs.
    AU_UNSAFE const wchar_t *line = ::GetCommandLineW();
    if (line == nullptr)
      return fail("env::arguments: the program has no command line");
    usize length = 0;
    // SAFETY: stops at the terminator.
    AU_UNSAFE while (line[length] != L'\0')++ length;
    if (length > win32::MAX_TEXT_)
      return fail("env::arguments: the command line is unreasonably long");
    const String line_utf8 = wide_to_utf8(line, length);
    const StringView text = line_utf8;

    // The rules of Microsoft's C library.
    Vec<String> result;
    usize at = 0;
    bool quoted = false;

    // The program: quotes only group, and a backslash is a backslash.
    String program;
    for (; at < text.size() && (quoted || (text[at] != ' ' && text[at] != '\t')); ++at)
    {
      if (text[at] == '"')
        quoted = !quoted;
      else
        program.push_back(text[at]);
    }
    result.push_back(std::move(program));

    for (;;)
    {
      while (at < text.size() && (text[at] == ' ' || text[at] == '\t'))
        ++at;
      if (at >= text.size())
        return result;

      String argument;
      quoted = false;
      while (at < text.size() && (quoted || (text[at] != ' ' && text[at] != '\t')))
      {
        usize backslashes = 0;
        for (; at < text.size() && text[at] == '\\'; ++at)
          ++backslashes;
        const bool quote = at < text.size() && text[at] == '"';
        // Before a quote, two backslashes mean one, and a single one makes the quote a character.
        for (usize i = 0; i < (quote ? backslashes / 2 : backslashes); ++i)
          argument.push_back('\\');
        if (!quote)
        {
          if (backslashes == 0)
          {
            argument.push_back(text[at]);
            ++at;
          }
          continue;
        }
        ++at;
        if (backslashes % 2 != 0)
          argument.push_back('"');
        else if (quoted && at < text.size() && text[at] == '"')
        {
          // Two quotes inside of quotes are one character.
          argument.push_back('"');
          ++at;
        }
        else
          quoted = !quoted;
      }
      result.push_back(std::move(argument));
    }
  }

  AUXID_API auto unset(StringView name) -> Result<void>
  {
    const Vec<wchar_t> wname = utf8_to_wide(name);
    // SAFETY: utf8_to_wide null-terminates; a null value removes the variable.
    AU_UNSAFE const int done = ::SetEnvironmentVariableW(wname.data(), nullptr);
    if (done == 0)
    {
      Error err = Error::os_last();
      if (static_cast<unsigned long>(err.code) == win32::ERROR_ENVVAR_NOT_FOUND_)
        return {}; // unsetting a missing variable is success (contract)
      return fail(std::move(err).ctx("env::unset"));
    }
    return {};
  }

  AUXID_API auto executable_path() -> Result<filesystem::Path>
  {
    Vec<wchar_t> buffer(512);
    for (int attempt = 0; attempt < 8; attempt++)
    {
      // SAFETY: writes at most buffer.size() units; a null module means this executable.
      AU_UNSAFE const unsigned long written =
          ::GetModuleFileNameW(nullptr, buffer.data(), static_cast<unsigned long>(buffer.size()));
      if (written == 0)
        return fail(std::move(Error::os_last()).ctx("env::executable_path"));
      if (static_cast<usize>(written) < buffer.size())
      {
        // SAFETY: written < buffer.size(), so the end stays inside the buffer.
        AU_UNSAFE return filesystem::Path(buffer.data(), buffer.data() + written);
      }
      buffer.resize(buffer.size() * 2);
    }
    return fail("env::executable_path: path length is unreasonable");
  }

#else

  AUXID_API auto find(StringView name) -> Option<String>
  {
    const String zname(name);
    // SAFETY: zname is null-terminated. The value is copied below before anything here can change it;
    // a set() or unset() on another thread at the same time is the caller's error (docs/OS-CONTRACT.md).
    AU_UNSAFE const char *value = ::getenv(zname.c_str());
    if (value == nullptr)
      return {};
    // SAFETY: getenv returns null-terminated text.
    AU_UNSAFE return String(value);
  }

  AUXID_API auto set(StringView name, StringView value) -> Result<void>
  {
    const String zname(name);
    const String zvalue(value);
    // SAFETY: both strings are null-terminated and setenv copies them. Not safe against a concurrent
    // find(); that is the caller's contract.
    AU_UNSAFE const int status = ::setenv(zname.c_str(), zvalue.c_str(), 1);
    if (status != 0)
      return fail(Error::os_last().ctx("env::set"));
    return {};
  }

  AUXID_API auto arguments() -> Result<Vec<String>>
  {
#  if defined(AU_PLATFORM_WASM)
    return fail("env::arguments: not available in a wasm sandbox");
#  elif defined(AU_PLATFORM_APPLE)
    // SAFETY: both point to variables that exist as long as the program runs.
    AU_UNSAFE const int count = *::_NSGetArgc();
    // SAFETY: as above.
    AU_UNSAFE char **const values = *::_NSGetArgv();
    Vec<String> result;
    for (int i = 0; i < count; ++i)
    {
      // SAFETY: argv holds count null-terminated strings.
      AU_UNSAFE result.push_back(String(values[i]));
    }
    return result;
#  else
    // SAFETY: both strings are literals.
    AU_UNSAFE std::FILE *file = std::fopen("/proc/self/cmdline", "rbe");
    if (file == nullptr)
      return fail(Error::os_last().ctx("env::arguments"));
    // Every argument ends with a zero byte, also an empty one.
    Vec<String> result;
    String argument;
    for (;;)
    {
      // SAFETY: file is open until the fclose below.
      AU_UNSAFE const int c = std::getc(file);
      if (c == EOF)
        break;
      if (c == 0)
      {
        result.push_back(std::move(argument));
        argument = String();
      }
      else
        argument.push_back(static_cast<char>(c));
    }
    // SAFETY: as above.
    AU_UNSAFE const bool failed = std::ferror(file) != 0;
    // SAFETY: opened above, and not used after this.
    AU_UNSAFE std::fclose(file);
    if (failed)
      return fail("env::arguments: could not read /proc/self/cmdline");
    return result;
#  endif
  }

  AUXID_API auto unset(StringView name) -> Result<void>
  {
    const String zname(name);
    // SAFETY: zname is null-terminated. Not safe against a concurrent find(); that is the caller's contract.
    AU_UNSAFE const int status = ::unsetenv(zname.c_str());
    if (status != 0)
      return fail(Error::os_last().ctx("env::unset"));
    return {};
  }

  AUXID_API auto executable_path() -> Result<filesystem::Path>
  {
#  if defined(AU_PLATFORM_WASM)
    // Honest absence (contract): a wasm sandbox has no executable image path.
    return fail("executable_path: not expressible in a wasm sandbox");
#  elif defined(AU_PLATFORM_APPLE)
    u32 size = 0;
    // SAFETY: with size 0 it writes nothing but the required size.
    AU_UNSAFE ::_NSGetExecutablePath(nullptr, &size);
    Vec<char> buffer(static_cast<usize>(size) + 1);
    // SAFETY: buffer holds the `size` bytes it asked for, plus one.
    AU_UNSAFE const int status = ::_NSGetExecutablePath(buffer.data(), &size);
    if (status != 0)
      return fail("env::executable_path: _NSGetExecutablePath failed after sizing");
    // SAFETY: the call above wrote null-terminated text.
    AU_UNSAFE return path_from_utf8(StringView(buffer.data(), compiler::strlen(buffer.data())));
#  else
    Vec<char> buffer(1024);
    for (int attempt = 0; attempt < 8; attempt++)
    {
      // SAFETY: writes at most buffer.size() bytes into buffer.
      AU_UNSAFE const isize written = ::readlink("/proc/self/exe", buffer.data(), buffer.size());
      if (written < 0)
        return fail(Error::os_last().ctx("env::executable_path"));
      if (static_cast<usize>(written) < buffer.size())
        // SAFETY: readlink wrote that many bytes.
        AU_UNSAFE return path_from_utf8(StringView(buffer.data(), static_cast<usize>(written)));
      buffer.resize(buffer.size() * 2);
    }
    return fail("env::executable_path: path length is unreasonable");
#  endif
  }

#endif

  AUXID_API auto get_or(StringView name, StringView fallback) -> String
  {
    auto found = find(name);
    if (found.has_value())
      return std::move(*found);
    return String(fallback);
  }

  namespace
  {
    [[nodiscard]] auto required_var(AU_NULL_TERMINATED const char *const name) -> Result<String>
    {
      auto found = find(name);
      if (!found.has_value())
        return fail("standard_dir: required environment variable {} is not set", name);
      return std::move(*found);
    }

    // Paths are assembled as au::String and converted to Path exactly once
    // at the return: keeps libc++ path instantiations (operator/, copies)
    // out of this TU — Homebrew LLVM 22.1.8 ICEs on heavy path codegen here.
    [[nodiscard]] auto joined(String base, StringView leaf) -> String
    {
      base.append("/");
      base.append(leaf);
      return base;
    }

    [[nodiscard]] auto temp_base() -> Result<String>
    {
#if AU_PLATFORM_WINDOWS
      auto temp = find("TEMP");
      if (!temp.has_value())
        temp = find("TMP");
      if (!temp.has_value())
        return fail("standard_dir: neither TEMP nor TMP is set");
      return std::move(*temp);
#else
      auto temp = find("TMPDIR");
      if (temp.has_value())
        return std::move(*temp);
      return String("/tmp");
#endif
    }

    [[nodiscard]] auto var_or_home_suffix(AU_NULL_TERMINATED const char *var,
                                          AU_NULL_TERMINATED const char *home_suffix) -> Result<String>
    {
      auto explicit_dir = find(var);
      if (explicit_dir.has_value())
        return std::move(*explicit_dir);
      auto home = AU_TRY(required_var("HOME"));
      return joined(std::move(home), home_suffix);
    }
  } // namespace

  // The per-OS mapping table is normative in docs/OS-CONTRACT.md; this is it.
  AUXID_API auto standard_dir(StandardDir dir, StringView app_name) -> Result<filesystem::Path>
  {
    auto build_dir = [&](Result<String> base_res) -> Result<String> {
      auto base = AU_TRY(std::move(base_res));
      return joined(std::move(base), app_name);
    };

    Result<String> resolved = fail("standard_dir: unknown StandardDir value");

#if AU_PLATFORM_WINDOWS
    switch (dir)
    {
    case StandardDir::Home:
      resolved = required_var("USERPROFILE");
      break;
    case StandardDir::Temp:
      resolved = temp_base();
      break;
    case StandardDir::Config:
      resolved = build_dir(required_var("APPDATA"));
      break;
    case StandardDir::Data:
      resolved = build_dir(required_var("LOCALAPPDATA"));
      break;
    case StandardDir::Cache: {
      auto base = build_dir(required_var("LOCALAPPDATA"));
      if (base.is_ok())
        resolved = joined(std::move(base.unwrap()), "cache");
      else
        resolved = std::move(base);
      break;
    }
    case StandardDir::Runtime: {
      auto base = build_dir(required_var("LOCALAPPDATA"));
      if (base.is_ok())
        resolved = joined(std::move(base.unwrap()), "runtime");
      else
        resolved = std::move(base);
      break;
    }
    }
#elif defined(AU_PLATFORM_APPLE)
    switch (dir)
    {
    case StandardDir::Home:
      resolved = required_var("HOME");
      break;
    case StandardDir::Temp:
      resolved = temp_base();
      break;
    case StandardDir::Config:
    case StandardDir::Data: {
      auto home = required_var("HOME");
      if (home.is_ok())
        resolved = joined(joined(std::move(home.unwrap()), "Library/Application Support"), app_name);
      else
        resolved = std::move(home);
      break;
    }
    case StandardDir::Cache: {
      auto home = required_var("HOME");
      if (home.is_ok())
        resolved = joined(joined(std::move(home.unwrap()), "Library/Caches"), app_name);
      else
        resolved = std::move(home);
      break;
    }
    case StandardDir::Runtime:
      resolved = build_dir(temp_base());
      break;
    }
#else
    switch (dir)
    {
    case StandardDir::Home:
      resolved = required_var("HOME");
      break;
    case StandardDir::Temp:
      resolved = temp_base();
      break;
    case StandardDir::Config:
      resolved = build_dir(var_or_home_suffix("XDG_CONFIG_HOME", ".config"));
      break;
    case StandardDir::Data:
      resolved = build_dir(var_or_home_suffix("XDG_DATA_HOME", ".local/share"));
      break;
    case StandardDir::Cache:
      resolved = build_dir(var_or_home_suffix("XDG_CACHE_HOME", ".cache"));
      break;
    case StandardDir::Runtime: {
      auto runtime = find("XDG_RUNTIME_DIR");
      if (runtime.has_value())
        resolved = joined(std::move(*runtime), app_name);
      else
        resolved = build_dir(temp_base()); // honest fallback, documented in the contract
      break;
    }
    }
#endif

    auto final_path = AU_TRY(std::move(resolved));
    return path_from_utf8(final_path);
  }
} // namespace au::env
