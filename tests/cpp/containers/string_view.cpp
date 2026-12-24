// Auxid: The Rigid C++ Platform.
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// SPDX-License-Identifier: Apache-2.0 OR MIT
// This source code is licensed under the Apache License, Version 2.0, or the MIT License, at your option.
// Copies of both licenses are in the LICENSE-APACHE and LICENSE-MIT files at the root of this project.

#include <auxid/macros.hpp>
#include <iterator>
#include <ranges>

import auxid;
import auxid.test;

using namespace au;

namespace
{
  // StringView works in constant expressions, from a string literal too.
  static_assert(StringView("hello").size() == 5);
  static_assert(StringView("hello") == StringView("hello") && !(StringView("hello") == StringView("help!")));
  static_assert(StringView("key=value").find('=') == 3 && StringView("abcabc").find("ca") == 2);
  static_assert(StringView("hello").starts_with("he") && StringView("hello").ends_with("llo"));
  static_assert(StringView("hello").substr(1, 3) == StringView("ell"));
  static_assert(StringView("a=b;c").find_first_of(";=") == 1 && StringView("  x").find_first_not_of(" ") == 2);
  static_assert(StringView("  padded \t\n").trim() == StringView("padded"));
  static_assert(StringView("a,b").contains(',') && !StringView("a,b").contains("ba"));
  static_assert(std::ranges::distance(StringView("a b  c").split_whitespace()) == 3);
  static_assert(std::input_iterator<SplitView::Iterator>);

  // The tokens of a split, collected.
  auto tokens(SplitView split) -> Vec<StringView>
  {
    Vec<StringView> out;
    for (StringView token : split)
      out.push_back(token);
    return out;
  }

  auto same(const Vec<StringView> &got, std::initializer_list<const char *> want) -> bool
  {
    if (got.size() != want.size())
      return false;
    usize i = 0;
    for (const char *w : want)
      if (!(got[i++] == StringView(w)))
        return false;
    return true;
  }

  struct StringViewBlock final : test::Block
  {
    [[nodiscard]] auto get_name() const -> const char * override
    {
      return "containers::string_view";
    }

    auto declare_tests() -> void override
    {
      add_test("find_of_sets", [this] { return find_of_sets(); });
      add_test("order", [this] { return order(); });
      add_test("trim", [this] { return trim(); });
      add_test("split_at_text", [this] { return split_at_text(); });
      add_test("split_at_any", [this] { return split_at_any(); });
      add_test("words", [this] { return words(); });
      add_test("lines", [this] { return lines(); });
      add_test("split_views_into_text", [this] { return split_views_into_text(); });
    }

    auto find_of_sets() -> bool
    {
      const StringView path("EFI/BOOT\\BOOTX64.EFI");
      return check_eq(path.find_first_of("/\\"), 3u, "first separator") &&
             check_eq(path.find_last_of("/\\"), 8u, "last separator") &&
             check_eq(path.find_first_of("/\\", 4), 8u, "first separator from pos") &&
             check_eq(path.find_last_of("/\\", 7), 3u, "last separator at or before pos") &&
             check_eq(path.find_first_of("#"), StringView::npos, "absent set") &&
             check_eq(path.find_first_of(""), StringView::npos, "empty set matches nothing") &&
             check_eq(StringView("xxab").find_first_not_of("x"), 2u, "first not of") &&
             check_eq(StringView("abxx").find_last_not_of("x"), 1u, "last not of") &&
             check_eq(StringView("xxxx").find_first_not_of("x"), StringView::npos, "all in set") &&
             check_eq(StringView("").find_last_of("x"), StringView::npos, "empty view") &&
             check_eq(StringView("abc").find_first_of("c", 10), StringView::npos, "pos past the end");
    }

    auto order() -> bool
    {
      // SAFETY: the array has two chars.
      AU_UNSAFE const StringView with_null("a\0", 2);
      const StringView sorted[] = {"", "A", "a", with_null, "ab", "b", "\x7f", "\x80", "\xff"};
      for (usize i = 0; i < 9; ++i)
        for (usize j = 0; j < 9; ++j)
          if ((sorted[i] < sorted[j]) != (i < j) || (sorted[i] >= sorted[j]) != (i >= j) ||
              (String(sorted[i]) < String(sorted[j])) != (i < j) || (String(sorted[i]) > sorted[j]) != (i > j) ||
              (sorted[i] <= String(sorted[j])) != (i <= j))
            return check(false, "by the bytes");
      static_assert(StringView("a") < StringView("b"));
      return check(String("a") < "b" && "b" > String("a"), "with a literal");
    }

    auto trim() -> bool
    {
      return check_eq(StringView(" \t value \r\n").trim(), StringView("value"), "whitespace both sides") &&
             check_eq(StringView("value").trim(), StringView("value"), "nothing to trim") &&
             check(StringView(" \t ").trim().empty(), "only whitespace") &&
             check(StringView("").trim().empty(), "empty") &&
             check_eq(StringView("--x-y--").trim("-"), StringView("x-y"), "custom set keeps inner chars");
    }

    auto split_at_text() -> bool
    {
      return check(same(tokens(StringView(",,a,b,,cd,").split(",")), {"", "", "a", "b", "", "cd", ""}),
                   "every separator ends a part") &&
             check(same(tokens(StringView("a, b,c, ").split(", ")), {"a", "b,c", ""}), "the whole separator") &&
             check(same(tokens(StringView("aaaaa").split("aa")), {"", "", "a"}), "from left to right") &&
             check(same(tokens(StringView("a=1").split("=")), {"a", "1"}), "key and value") &&
             check(same(tokens(StringView("").split(",")), {""}), "empty text is one empty part") &&
             check(same(tokens(StringView(",").split(",")), {"", ""}), "one separator, two parts") &&
             check(same(tokens(StringView("ab").split("abc")), {"ab"}), "a separator that is too long") &&
             check(same(tokens(StringView("ab").split("")), {"ab"}), "an empty separator");
    }

    auto split_at_any() -> bool
    {
      return check(same(tokens(StringView("a=1;;b").split_at_any_of("=;")), {"a", "1", "", "b"}),
                   "several separators") &&
             check(same(tokens(StringView("").split_at_any_of("=;")), {""}), "empty text") &&
             check(same(tokens(StringView("ab").split_at_any_of("")), {"ab"}), "no separators");
    }

    auto words() -> bool
    {
      return check(same(tokens(StringView("  one two\t\r\nthree ").split_whitespace()), {"one", "two", "three"}),
                   "words") &&
             check(same(tokens(StringView("solo").split_whitespace()), {"solo"}), "one word") &&
             check(tokens(StringView("").split_whitespace()).empty() &&
                       tokens(StringView(" \t \n").split_whitespace()).empty(),
                   "no word");
    }

    auto lines() -> bool
    {
      return check(same(tokens(StringView("a\n\nb\n").lines()), {"a", "", "b"}), "nothing after the last break") &&
             check(same(tokens(StringView("a\nb").lines()), {"a", "b"}), "no break at the end") &&
             check(same(tokens(StringView("a\r\nb\rc\r\r\nd\r").lines()), {"a", "b\rc\r", "d\r"}),
                   "carriage returns") &&
             check(tokens(StringView("").lines()).empty() && same(tokens(StringView("\n").lines()), {""}), "empty");
    }

    auto split_views_into_text() -> bool
    {
      const String text("alpha beta");
      const StringView view(text.data(), text.size());
      auto it = view.split(" ").begin();
      const StringView first = *it;
      ++it;
      const StringView second = *it++;
      return check(first.data() == text.data(), "first token points into the text") &&
             check(second.data() == text.data() + 6, "second token too") &&
             check(it == std::default_sentinel, "then the end") &&
             check(SplitView::Iterator() == std::default_sentinel, "a default iterator is past the end");
    }
  };

  const test::AutoRegister<StringViewBlock> _registered;
} // namespace
