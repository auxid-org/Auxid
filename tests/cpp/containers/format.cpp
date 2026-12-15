// Auxid: The Rigid C++ Platform.
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// SPDX-License-Identifier: Apache-2.0 OR MIT
// This source code is licensed under the Apache License, Version 2.0, or the MIT License, at your option.
// Copies of both licenses are in the LICENSE-APACHE and LICENSE-MIT files at the root of this project.

import auxid;
import auxid.test;

using namespace au;

namespace
{
  struct FormatBlock final : test::Block
  {
    [[nodiscard]] auto get_name() const -> const char * override
    {
      return "containers::format";
    }

    auto declare_tests() -> void override
    {
      add_test("std_format_string", [this] { return std_format_string(); });
      add_test("logger_format_string", [this] { return logger_format_string(); });
      add_test("string_format_specs", [this] { return string_format_specs(); });
    }

    auto std_format_string() -> bool
    {
      const String s("hello");
      const StringView sv("world");
      return check_eq(String::format("{}", s), "hello", "String::format with String") &&
             check_eq(String::format("{}", sv), "world", "String::format with StringView");
    }

    // Auxid's strings and errors format like std::string_view: width, fill and alignment apply.
    auto string_format_specs() -> bool
    {
      const String s("ab");
      const StringView sv("cd");
      const Error error(ErrorDomain::Parse, 22, String("not a digit"));
      return check_eq(String::format("[{:>4}]", s), "[  ab]", "String with a width") &&
             check_eq(String::format("[{:*<4}]", sv), "[cd**]", "StringView with fill") &&
             check_eq(String::format("[{:.5}]", error), "[parse]", "Error with a precision") &&
             check_eq(String::format("[{:-^6}]", s), "[--ab--]", "String centred") &&
             check_eq(String::format("[{:>3.1}]", StringView("\xC3\xA9t\xC3\xA9")), "[  \xC3\xA9]",
                      "UTF-8 width and precision count code points");
    }

    auto logger_format_string() -> bool
    {
      const String s("format regression");
      auxid::get_thread_logger().error("{}", s);
      return true;
    }
  };

  const test::AutoRegister<FormatBlock> _registered;
} // namespace
