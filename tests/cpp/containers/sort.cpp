// Auxid: The Rigid C++ Platform.
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// SPDX-License-Identifier: Apache-2.0 OR MIT
// This source code is licensed under the Apache License, Version 2.0, or the MIT License, at your option.
// Copies of both licenses are in the LICENSE-APACHE and LICENSE-MIT files at the root of this project.

#include <algorithm>
#include <array>
#include <limits>
#include <memory>
#include <utility>

import auxid;
import auxid.test;

using namespace au;

namespace
{
  struct Item
  {
    u32 key = 0;
    u32 place = 0; // Where it was at first.
  };

  // Numbers that look random, and are the same in every run.
  auto next(u32 &state) -> u32
  {
    state = state * 1664525u + 1013904223u;
    return state >> 16;
  }

  struct SortBlock final : test::Block
  {
    [[nodiscard]] auto get_name() const -> const char * override
    {
      return "containers::sort";
    }

    auto declare_tests() -> void override
    {
      add_test("like_stable_sort", [this] { return like_stable_sort(); });
      add_test("comparison_that_contradicts_itself", [this] { return comparison_that_contradicts_itself(); });
      add_test("what_it_takes", [this] { return what_it_takes(); });
      add_test("values_that_only_move", [this] { return values_that_only_move(); });
      add_test("not_a_number", [this] { return not_a_number(); });
      add_test("unique", [this] { return unique(); });
    }

    auto like_stable_sort() -> bool
    {
      u32 state = 1;
      for (usize size = 0; size < 300; ++size)
        for (const u32 kinds : {1u, 3u, 40u, 60000u})
        {
          Vec<Item> items;
          for (usize i = 0; i < size; ++i)
            items.push_back(Item{next(state) % kinds, static_cast<u32>(i)});
          Vec<Item> expected = items;
          const auto before = [](const Item &a, const Item &b) -> bool { return a.key < b.key; };
          std::stable_sort(expected.begin(), expected.end(), before);
          sort_by(items, before);
          for (usize i = 0; i < size; ++i)
            if (items[i].key != expected[i].key || items[i].place != expected[i].place)
              return check(false, "like std::stable_sort");
        }
      return true;
    }

    // Everything is still there, once.
    auto comparison_that_contradicts_itself() -> bool
    {
      u32 state = 2;
      for (usize size = 0; size < 200; ++size)
        for (u32 kind = 0; kind < 4; ++kind)
        {
          Vec<Item> items;
          for (usize i = 0; i < size; ++i)
            items.push_back(Item{next(state) % 5, static_cast<u32>(i)});
          sort_by(items, [&](const Item &a, const Item &b) -> bool {
            return kind == 0 || (kind == 1 && a.key <= b.key) || (kind == 2 && next(state) % 2 == 0);
          });
          Vec<bool> seen(size, false);
          for (const Item &x : items)
          {
            if (x.place >= size || seen[x.place])
              return check(false, "every element once");
            seen[x.place] = true;
          }
          if (items.size() != size)
            return check(false, "as many as before");
        }
      return true;
    }

    auto what_it_takes() -> bool
    {
      struct Owner
      {
        Vec<String> names;
      };

      Owner owner;
      owner.names.push_back("b");
      owner.names.push_back("c");
      owner.names.push_back("a");
      sort(owner.names);
      std::array<int, 4> four = {3, 1, 2, 0};
      sort(four);
      int plain[3] = {3, 1, 2};
      sort(plain);
      Vec<int> part = {9, 3, 2, 1, 0};
      sort(Span<int>(part).subspan(1, 3));
      Vec<int> none;
      sort(none);
      return check_eq(owner.names[0], "a", "a member") && check_eq(owner.names[2], "c", "a member, at the end") &&
             check(four == std::array<int, 4>{0, 1, 2, 3}, "std::array") &&
             check(plain[0] == 1 && plain[2] == 3, "an array") && check(part == Vec<int>{9, 1, 2, 3, 0}, "a Span") &&
             check(none.empty(), "nothing");
    }

    auto values_that_only_move() -> bool
    {
      Vec<std::unique_ptr<int>> items;
      for (int i = 0; i < 100; ++i)
        items.push_back(std::make_unique<int>(i * 37 % 100));
      sort_by(items, [](const std::unique_ptr<int> &a, const std::unique_ptr<int> &b) -> bool { return *a < *b; });
      for (int i = 0; i < 100; ++i)
        if (!items[static_cast<usize>(i)] || *items[static_cast<usize>(i)] != i)
          return check(false, "unique_ptr");
      return true;
    }

    auto not_a_number() -> bool
    {
      Vec<f64> items;
      for (int i = 0; i < 50; ++i)
        items.push_back(i % 7 == 0 ? std::numeric_limits<f64>::quiet_NaN() : static_cast<f64>(50 - i));
      sort(items);
      usize count = 0;
      for (const f64 x : items)
        count += x != x ? 1 : 0;
      return check_eq(items.size(), usize{50}, "size") && check_eq(count, usize{8}, "NaN is still there");
    }

    auto unique() -> bool
    {
      Vec<int> items = {3, 1, 3, 2, 1, 1};
      sort_unique(items);
      Vec<String> names;
      names.push_back("b");
      names.push_back("a");
      names.push_back("b");
      sort_unique(names);
      Vec<int> none;
      sort_unique(none);
      return check(items == Vec<int>{1, 2, 3}, "numbers") && check_eq(names.size(), usize{2}, "two names") &&
             check_eq(names[1], "b", "the last name") && check(none.empty(), "nothing");
    }
  };

  const test::AutoRegister<SortBlock> _registered;
} // namespace
