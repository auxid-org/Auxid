// Auxid: The Rigid C++ Platform.
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// SPDX-License-Identifier: Apache-2.0 OR MIT
// This source code is licensed under the Apache License, Version 2.0, or the MIT License, at your option.
// Copies of both licenses are in the LICENSE-APACHE and LICENSE-MIT files at the root of this project.

// OS-CONTRACT conformance: auxid.env.
// OS-CONTRACT conformance: files in auxid.fs.

#include <auxid/macros.hpp>

// Textual <filesystem>, like in auxid-env.cpp.
#include <filesystem>

import auxid;
import auxid.test;

using namespace au;

namespace
{
  struct FsBlock final : test::Block
  {
    [[nodiscard]] auto get_name() const -> const char * override
    {
      return "os::fs";
    }

    auto declare_tests() -> void override
    {
      add_test("write_append_read", [this] { return with_directory(&FsBlock::write_append_read); });
      add_test("any_size_and_bytes", [this] { return with_directory(&FsBlock::any_size_and_bytes); });
      add_test("limits", [this] { return with_directory(&FsBlock::limits); });
      add_test("errors", [this] { return with_directory(&FsBlock::errors); });
      add_test("try_without_a_value", [this] { return with_directory(&FsBlock::try_without_a_value); });
    }

    auto with_directory(auto (FsBlock::*run)(const filesystem::Path &)->bool) -> bool
    {
      const auto temp = filesystem::temp_directory_path();
      if (!check(temp.is_ok(), "a temporary directory"))
        return false;
      const filesystem::Path dir =
          temp.unwrap() / filesystem::make_path(StringView("auxid-\xE6\xB8\xAC-") + Guid::generate().to_string());
      if (!check(filesystem::create_directory(dir).is_ok(), "made"))
        return false;
      const bool ok = (this->*run)(dir);
      return check(filesystem::remove_all(dir).is_ok(), "removed") && ok;
    }

    auto holds(const filesystem::Path &p, StringView wanted) -> bool
    {
      const auto text = filesystem::read_file(p);
      return text.is_ok() && StringView(text.unwrap()) == wanted;
    }

    auto write_append_read(const filesystem::Path &dir) -> bool
    {
      const filesystem::Path p = dir / "a.txt";
      return check(filesystem::append_file(p, "one\r\n").is_ok() && holds(p, "one\r\n"), "append makes the file") &&
             check(filesystem::append_file(p, "two").is_ok() && holds(p, "one\r\ntwo"), "append") &&
             check(filesystem::write_file(p, "x").is_ok() && holds(p, "x"), "write replaces") &&
             check(filesystem::write_file(p, "").is_ok() && holds(p, ""), "nothing");
    }

    auto any_size_and_bytes(const filesystem::Path &dir) -> bool
    {
      const filesystem::Path p = dir / "b";
      for (const usize size : {usize{1}, usize{65535}, usize{65536}, usize{65537}, usize{300000}})
      {
        String data;
        for (usize i = 0; i < size; ++i)
          data.push_back(static_cast<char>(i * 7 % 256));
        if (!check(filesystem::write_file(p, data).is_ok() && holds(p, data), "the same bytes"))
          return false;
      }
      return true;
    }

    auto limits(const filesystem::Path &dir) -> bool
    {
      const filesystem::Path p = dir / "c";
      return check(filesystem::write_file(p, "12345").is_ok(), "written") &&
             check(filesystem::read_file(p, 5).is_ok(), "as large as the limit") &&
             check(filesystem::read_file(p, 4).is_err(), "larger than the limit") &&
             check(filesystem::read_file(p, 0).is_err(), "nothing allowed");
    }

    auto errors(const filesystem::Path &dir) -> bool
    {
      const auto missing = filesystem::read_file(dir / "missing");
      // SAFETY: the array has six chars.
      AU_UNSAFE const StringView cut("a\0.txt", 6);
      return check(missing.is_err() && missing.unwrap_err().domain == ErrorDomain::Fs, "a missing file") &&
             check(StringView(missing.unwrap_err().describe()).contains("missing"), "the message has the name") &&
             check(filesystem::read_file(dir).is_err(), "a directory") &&
             check(filesystem::write_file(dir, "x").is_err(), "writing to a directory") &&
             check(filesystem::write_file(dir / "no" / "file", "x").is_err(), "no such directory") &&
             check(filesystem::read_file("/no/such/file").is_err(), "a literal") &&
             check(filesystem::write_file(dir / "a", "x").is_ok(), "written") &&
             check(filesystem::read_file(dir / filesystem::make_path(cut)).is_err(), "a name with a null in it");
    }

    static auto save(const filesystem::Path &p) -> Result<usize>
    {
      AU_TRY(filesystem::write_file(p, "abc"));
      const String text = AU_TRY(filesystem::read_file(p));
      return text.size();
    }

    auto try_without_a_value(const filesystem::Path &dir) -> bool
    {
      const auto good = save(dir / "d");
      return check(good.is_ok() && good.unwrap() == 3, "goes on") && check(save(dir).is_err(), "returns the error");
    }
  };

  const test::AutoRegister<FsBlock> _registered;
} // namespace
