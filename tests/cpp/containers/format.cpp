// Auxid: The Rigid C++ Platform.
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// SPDX-License-Identifier: Apache-2.0 OR MIT
// This source code is licensed under the Apache License, Version 2.0, or the MIT License, at your option.
// Copies of both licenses are in the LICENSE-APACHE and LICENSE-MIT files at the root of this project.

// A type of the user's own gets formatted through <auxid/format.hpp>, which declares fmt.
#include <auxid/format.hpp>

import auxid;
import auxid.test;

using namespace au;

namespace
{
  struct Point
  {
    int x;
    int y;
  };
} // namespace

// Formats as "(x, y)", with string_view's specs (width, fill, alignment) applied to the whole.
template<> struct fmt::formatter<Point> : fmt::formatter<fmt::string_view>
{
  auto format(const Point &p, fmt::format_context &ctx) const -> fmt::format_context::iterator
  {
    char text[32];
    const auto written = fmt::format_to_n(text, sizeof(text), "({}, {})", p.x, p.y);
    return fmt::formatter<fmt::string_view>::format(fmt::string_view(text, written.size), ctx);
  }
};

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
      add_test("string_format", [this] { return string_format(); });
      add_test("logger_format_string", [this] { return logger_format_string(); });
      add_test("string_format_specs", [this] { return string_format_specs(); });
      add_test("user_formatter", [this] { return user_formatter(); });
    }

    auto string_format() -> bool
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

    auto user_formatter() -> bool
    {
      const Point p{3, -4};
      auxid::get_thread_logger().trace("user type in the logger: {}", p);
      return check_eq(String::format("{}", p), "(3, -4)", "a user type's fmt::formatter") &&
             check_eq(String::format("[{:>9}] {}", p, String("and a String")), "[  (3, -4)] and a String",
                      "a user type's formatter with a width, beside an Auxid String");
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
