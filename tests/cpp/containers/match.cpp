// Auxid: The Rigid C++ Platform.
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// SPDX-License-Identifier: Apache-2.0 OR MIT
// This source code is licensed under the Apache License, Version 2.0, or the MIT License, at your option.
// Copies of both licenses are in the LICENSE-APACHE and LICENSE-MIT files at the root of this project.

#include <array>
#include <utility>
#include <variant>

import auxid;
import auxid.test;

using namespace au;

namespace
{
  struct Circle
  {
    i32 radius;
  };

  struct Rect
  {
    i32 width;
    i32 height;
  };

  using Shape = std::variant<Circle, Rect, String>;

  struct MatchBlock final : test::Block
  {
    [[nodiscard]] auto get_name() const -> const char * override
    {
      return "containers::match";
    }

    auto declare_tests() -> void override
    {
      add_test("each_type", [this] { return each_type(); });
      add_test("changes_the_value", [this] { return changes_the_value(); });
      add_test("does_not_convert", [this] { return does_not_convert(); });
      add_test("two_elements", [this] { return two_elements(); });
      add_test("split", [this] { return split(); });
      add_test("cell", [this] { return cell(); });
    }

    static auto size_of(const Shape &shape) -> i32
    {
      // The order of the cases does not matter.
      return match(
          shape, [](const Rect &r) -> i32 { return r.width * r.height; },
          [](const String &s) -> i32 { return static_cast<i32>(s.size()); },
          [](const Circle &c) -> i32 { return 3 * c.radius * c.radius; });
    }

    auto each_type() -> bool
    {
      return check_eq(size_of(Circle{2}), 12, "a circle") && check_eq(size_of(Rect{2, 3}), 6, "a rect") &&
             check_eq(size_of(String("four")), 4, "a text");
    }

    auto changes_the_value() -> bool
    {
      Shape shape = Rect{2, 3};
      match(
          shape, [](Circle &c) -> void { c.radius = 0; }, [](Rect &r) -> void { r.width = 5; },
          [](String &s) -> void { s = "changed"; });
      return check_eq(size_of(shape), 15, "the width changed");
    }

    auto does_not_convert() -> bool
    {
      const auto name = [](const std::variant<i32, bool, f64> &v) -> i32 {
        return match(v, [](i32) -> i32 { return 1; }, [](f64) -> i32 { return 2; }, [](bool) -> i32 { return 3; });
      };
      return check_eq(name(true), 3, "a bool") && check_eq(name(2.5), 2, "a float") && check_eq(name(7), 1, "an int");
    }

    auto two_elements() -> bool
    {
      Vec<String> names;
      names.push_back("a");
      names.push_back("b");
      with_two_elements(names, 1, 0, [](String &to, const String &from) -> void { to += from; });
      std::array<i32, 2> pair{1, 2};
      with_two_elements(pair, 0, 1, [](i32 &a, i32 &b) -> void { std::swap(a, b); });
      return check_eq(names[1], "ba", "the first is added to the second") && check_eq(pair[0], 2, "swapped");
    }

    auto split() -> bool
    {
      Vec<i32> numbers;
      for (i32 i = 0; i < 5; ++i)
        numbers.push_back(i);
      bool sizes = false;
      with_split_at(numbers, 2, [&sizes](Span<i32> left, Span<i32> right) -> void {
        sizes = left.size() == 2 && right.size() == 3;
        left[0] = right[2];
        right[0] = left[1];
      });
      with_split_at(numbers, 5, [&sizes](Span<i32>, Span<i32> right) -> void { sizes = sizes && right.empty(); });
      return check(sizes, "sizes") && check_eq(numbers[0], 4, "left") && check_eq(numbers[2], 1, "right");
    }

    auto cell() -> bool
    {
      const Cell<i32> asked;
      asked.set(asked.get() + 1);
      asked.set(asked.get() + 1);
      const Cell<bool> done(true);
      return check_eq(asked.get(), 2, "counted") && check(done.get(), "starts with its value");
    }
  };

  const test::AutoRegister<MatchBlock> _registered;
} // namespace
