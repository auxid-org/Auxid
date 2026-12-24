// Auxid: The Rigid C++ Platform.
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// SPDX-License-Identifier: Apache-2.0 OR MIT
// This source code is licensed under the Apache License, Version 2.0, or the MIT License, at your option.
// Copies of both licenses are in the LICENSE-APACHE and LICENSE-MIT files at the root of this project.

#include <type_traits>
#include <utility>

import auxid;
import auxid.test;

using namespace au;

namespace
{
  struct Shape
  {
    Shape() = default;
    Shape(const Shape &) = delete;
    auto operator=(const Shape &) -> Shape & = delete;
    virtual auto area() const -> i32 = 0;

protected:
    ~Shape() = default; // Not virtual, on purpose.
  };

  struct Label
  {
    String text = String("a text that is too long to be stored inside the string itself");
  };

  // Its Shape is not at the start.
  struct Square final : Label, Shape
  {
    explicit Square(i32 s, i32 *count) : side(s), gone(count)
    {
    }

    ~Square()
    {
      ++*gone;
    }

    auto area() const -> i32 override
    {
      return side * side;
    }

    i32 side;
    i32 *gone;
  };

  auto twice(i32 x) -> i32
  {
    return 2 * x;
  }

  struct FunctionBlock final : test::Block
  {
    [[nodiscard]] auto get_name() const -> const char * override
    {
      return "memory::function";
    }

    auto declare_tests() -> void override
    {
      add_test("calls", [this] { return calls(); });
      add_test("owns_what_it_captured", [this] { return owns(); });
      add_test("replaces_itself", [this] { return replaces(); });
      add_test("goes_to_another_thread", [this] { return sends(); });
      add_test("dyn_box", [this] { return dyn_box(); });
    }

    auto calls() -> bool
    {
      static_assert(!std::is_copy_constructible_v<Function<auto()->void>>);
      static_assert(std::is_nothrow_move_constructible_v<Function<auto()->void>>);
      // A result that would have to be converted could be a view of something that ends.
      static_assert(!std::is_constructible_v<Function<auto()->StringView>, String (*)()>);

      i32 sum = 0;
      Function<auto(i32)->void> add = [&sum](i32 x) -> void { sum += x; };
      add(3);
      add(4);
      Function<auto(i32)->i32> named = &twice;
      Function<auto(Box<i32>)->Box<i32>> passes = [](Box<i32> x) -> Box<i32> { return x; };
      Function<auto()->void> ignores = []() -> i32 { return 1; };
      ignores();
      const Box<i32> back = passes(make_box<i32>(5));
      return check(sum == 7, "keeps what it changed") && check(named(21) == 42, "a function") &&
             check(back && *back == 5, "moves arguments and results");
    }

    auto owns() -> bool
    {
      const auto counted = make_arc<i32>(1);
      {
        Function<auto()->i32> a = [counted]() -> i32 { return *counted; };
        Function<auto()->i32> b = std::move(a);
        if (!check(counted.use_count() == 2 && b() == 1, "moving does not copy"))
          return false;
        b = []() -> i32 { return 2; };
        if (!check(counted.use_count() == 1 && b() == 2, "assigning frees the old one"))
          return false;
      }
      Vec<Function<auto()->i32>> all;
      for (i32 i = 0; i < 10; ++i)
        all.push_back([i, counted]() -> i32 { return i; });
      i32 sum = 0;
      for (auto &f : all)
        sum += f();
      all.clear();
      return check(sum == 45, "in a Vec") && check(counted.use_count() == 1, "all of them are freed");
    }

    auto replaces() -> bool
    {
      struct Node
      {
        Function<auto()->i32> next;
      };

      Function<auto()->i32> f = [node = Node{[]() -> i32 { return 7; }}]() mutable -> i32 { return node.next(); };
      Function<auto()->i32> &same = f;
      f = std::move(same);
      return check(f() == 7, "moving to itself changes nothing");
    }

    auto sends() -> bool
    {
      SendFunction<auto(i32)->i32> work = [list = Vec<i32>{1, 2}](i32 x) mutable -> i32 {
        list.push_back(x);
        return static_cast<i32>(list.size());
      };
#if !defined(__EMSCRIPTEN__) || defined(__EMSCRIPTEN_PTHREADS__)
      auto thread = Thread::create([w = std::move(work)]() mutable -> void { static_cast<void>(w(3)); });
      if (!check(thread.is_ok(), "the thread starts"))
        return false;
      thread.unwrap().join();
      return true;
#else
      return check(work(3) == 3, "there are no threads here");
#endif
    }

    auto dyn_box() -> bool
    {
#if !defined(_WIN32)
      static_assert(sizeof(Box<Square>) == sizeof(void *), "a plain Box stays one pointer");
#endif
      i32 gone = 0;
      {
        Vec<DynBox<Shape>> shapes;
        shapes.push_back(make_box<Square>(2, &gone));
        shapes.push_back(make_box<Square>(3, &gone));
        DynBox<Shape> empty;
        i32 sum = 0;
        for (const auto &s : shapes)
          sum += s->area();
        if (!check(sum == 13, "calls the class it has") || !check(!empty, "starts empty"))
          return false;
        shapes[0] = make_box<Square>(4, &gone);
        if (!check(gone == 1 && shapes[0]->area() == 16, "assigning destroys the old one"))
          return false;
        empty = std::move(shapes[1]);
        empty.reset();
        if (!check(gone == 2, "reset destroys it"))
          return false;
      }
      return check(gone == 3, "every object is destroyed once");
    }
  };

  const test::AutoRegister<FunctionBlock> _registered;
} // namespace
