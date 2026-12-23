// Auxid: The Rigid C++ Platform.
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// SPDX-License-Identifier: Apache-2.0 OR MIT
// This source code is licensed under the Apache License, Version 2.0, or the MIT License, at your option.
// Copies of both licenses are in the LICENSE-APACHE and LICENSE-MIT files at the root of this project.

// Every checked access has to stop the program in release builds too, instead of reading what is not there.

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
  static_assert(StringView("abc")[2] == 'c' && StringView("abc").back() == 'c');
  static_assert(StringView("abc").get_unchecked(1) == 'b');

  struct BoundsBlock final : test::Block
  {
    [[nodiscard]] auto get_name() const -> const char * override
    {
      return "containers::bounds";
    }

    auto declare_tests() -> void override
    {
      add_test("inside", [this] { return inside(); });
#if defined(__linux__) || defined(__APPLE__)
      add_test("outside_option", [this] { return outside_option(); });
      add_test("outside_string", [this] { return outside_string(); });
      add_test("outside_vec", [this] { return outside_vec(); });
#endif
    }

    auto inside() -> bool
    {
      CompactVec<i32> vec;
      vec.push_back(1);
      vec.push_back(2);
      vec.get_unchecked(0) = 7;
      const CompactVec<i32> &fixed = vec;
      const String text("abc");
      return check_eq(vec[0], 7, "vec[0]") && check_eq(fixed[1], 2, "const vec[1]") &&
             check_eq(vec.back(), 2, "vec.back()") && check_eq(fixed.back(), 2, "const vec.back()") &&
             check_eq(fixed.get_unchecked(1), 2, "const get_unchecked(1)") &&
             check_eq(text.back(), 'c', "text.back()") && check_eq(StringView(text)[2], 'c', "view[2]");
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

    auto outside_option() -> bool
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

    auto outside_string() -> bool
    {
      volatile char sink = 0;
      const StringView view = "abc";
      String text;
      const String fixed;
      return check(stops([&] { sink = view[3]; }), "view[3] stops") &&
             check(stops([&] { sink = view[static_cast<usize>(-1)]; }), "view[-1] stops") &&
             check(stops([&] { sink = StringView().back(); }), "view.back() stops") &&
             check(stops([&] { sink = text.back(); }), "text.back() stops") &&
             check(stops([&] { sink = fixed.back(); }), "const text.back() stops") &&
             check_not(stops([&] { sink = view[2]; }), "view[2] does not stop");
    }

    auto outside_vec() -> bool
    {
      volatile i32 sink = 0;
      CompactVec<i32> vec;
      const CompactVec<i32> empty;
      TinyVec<i32> tiny;
      vec.push_back(1);
      return check(stops([&] { sink = vec[1]; }), "vec[1] stops") &&
             check(stops([&] { vec[1] = 5; }), "writing vec[1] stops") &&
             check(stops([&] { sink = empty[0]; }), "const vec[0] stops") &&
             check(stops([&] { sink = empty.back(); }), "const vec.back() stops") &&
             check(stops([&] { sink = tiny.back(); }), "tiny.back() stops") &&
             check_not(stops([&] { sink = vec[0]; }), "vec[0] does not stop");
    }
#endif
  };

  const test::AutoRegister<BoundsBlock> _registered;
} // namespace
