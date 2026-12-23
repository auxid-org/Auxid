// Auxid: The Rigid C++ Platform.
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// SPDX-License-Identifier: Apache-2.0 OR MIT
// This source code is licensed under the Apache License, Version 2.0, or the MIT License, at your option.
// Copies of both licenses are in the LICENSE-APACHE and LICENSE-MIT files at the root of this project.

#include <optional>
#include <utility>

#if defined(__linux__) || defined(__APPLE__)
#  include <sys/wait.h>
#  include <unistd.h>
#endif

import auxid;
import auxid.test;

using namespace au;

namespace
{
  struct OptionBlock final : test::Block
  {
    [[nodiscard]] auto get_name() const -> const char * override
    {
      return "containers::option";
    }

    auto declare_tests() -> void override
    {
      add_test("some_and_none", [this] { return some_and_none(); });
      add_test("complex_type", [this] { return complex_type(); });
      add_test("std_interop_some", [this] { return std_interop_some(); });
      add_test("std_interop_none", [this] { return std_interop_none(); });
      add_test("std_interop_move", [this] { return std_interop_move(); });
#if defined(__linux__) || defined(__APPLE__)
      add_test("empty_stops_the_program", [this] { return empty_stops_the_program(); });
#endif
    }

    auto some_and_none() -> bool
    {
      Option<i32> opt1 = 42;
      if (!check(opt1.is_some(), "opt1.is_some()"))
        return false;
      if (!check_not(opt1.is_none(), "!opt1.is_none()"))
        return false;
      if (!check_eq(opt1.unwrap(), 42, "opt1.unwrap() == 42"))
        return false;

      Option<i32> opt2 = containers::nullopt;
      return check(opt2.is_none(), "opt2.is_none()") && check_not(opt2.is_some(), "!opt2.is_some()") &&
             check_eq(opt2.value_or(10), 10, "opt2.value_or(10) == 10");
    }

    auto complex_type() -> bool
    {
      Option<String> str_opt = String("Test");
      if (!check(str_opt.has_value(), "str_opt.has_value()"))
        return false;
      if (!check_eq(str_opt.unwrap(), "Test", "str_opt.unwrap() == \"Test\""))
        return false;

      str_opt = containers::nullopt;
      return check(str_opt.is_none(), "str_opt.is_none() after reset");
    }

    auto std_interop_some() -> bool
    {
      std::optional<i32> from_std{42};
      Option<i32> ours = from_std;
      if (!check(ours.is_some(), "ours.is_some()"))
        return false;
      if (!check_eq(ours.unwrap(), 42, "ours.unwrap() == 42"))
        return false;

      std::optional<i32> back_to_std = ours;
      return check(back_to_std.has_value(), "back_to_std.has_value()") &&
             check_eq(*back_to_std, 42, "*back_to_std == 42");
    }

    auto std_interop_none() -> bool
    {
      std::optional<i32> empty;
      Option<i32> ours = empty;
      if (!check(ours.is_none(), "ours.is_none()"))
        return false;

      std::optional<i32> back_to_std = ours;
      return check_not(back_to_std.has_value(), "!back_to_std.has_value()");
    }

    auto std_interop_move() -> bool
    {
      std::optional<String> from_std{String("hello")};
      Option<String> ours = std::move(from_std);
      return check(ours.is_some(), "ours.is_some()") && check_eq(ours.unwrap(), "hello", "ours.unwrap() == \"hello\"");
    }

#if defined(__linux__) || defined(__APPLE__)
    // Whether `use` ends the program, in a child process.
    template<typename F> [[nodiscard]] static auto stops(F use) -> bool
    {
      const pid_t child = ::fork();
      if (child == 0)
      {
        ::close(STDERR_FILENO);
        use();
        ::_exit(0);
      }
      int status = 0;
      if (child < 0 || ::waitpid(child, &status, 0) != child)
        return false;
      return !WIFEXITED(status) || WEXITSTATUS(status) != 0;
    }

    // In release builds too.
    auto empty_stops_the_program() -> bool
    {
      Option<i32> number = containers::nullopt;
      const Option<i32> fixed = containers::nullopt;
      Option<String> text = containers::nullopt;
      const Option<String> fixed_text = containers::nullopt;
      volatile usize sink = 0;
      return check(stops([&] { sink = static_cast<usize>(*number); }), "* stops") &&
             check(stops([&] { sink = static_cast<usize>(*fixed); }), "const * stops") &&
             check(stops([&] { sink = text->size(); }), "-> stops") &&
             check(stops([&] { sink = fixed_text->size(); }), "const -> stops") &&
             check_not(stops([&] { sink = number.is_none() ? 1 : 0; }), "is_none() does not stop");
    }
#endif
  };

  const test::AutoRegister<OptionBlock> _registered;
} // namespace
