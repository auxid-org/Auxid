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
  static_assert(std::ranges::distance(StringView("a b  c").split(" ")) == 3);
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
      add_test("split_skip_empty", [this] { return split_skip_empty(); });
      add_test("split_keep_empty", [this] { return split_keep_empty(); });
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

    auto split_skip_empty() -> bool
    {
      return check(same(tokens(StringView(",,a,b,,cd,").split(",")), {"a", "b", "cd"}), "runs collapse") &&
             check(same(tokens(StringView("one two\tthree").split(" \t")), {"one", "two", "three"}),
                   "several delimiters") &&
             check(same(tokens(StringView("solo").split(",")), {"solo"}), "no delimiter") &&
             check(tokens(StringView("").split(",")).empty(), "empty text") &&
             check(tokens(StringView(",,,").split(",")).empty(), "only delimiters");
    }

    auto split_keep_empty() -> bool
    {
      const auto keep = SplitMode::KeepEmpty;
      return check(same(tokens(StringView(",,a,b,,cd,").split(",", keep)), {"", "", "a", "b", "", "cd", ""}),
                   "every delimiter ends a token") &&
             check(same(tokens(StringView("a=1").split("=", keep)), {"a", "1"}), "key and value") &&
             check(same(tokens(StringView("").split(",", keep)), {""}), "empty text is one empty token") &&
             check(same(tokens(StringView(",").split(",", keep)), {"", ""}), "one delimiter, two tokens");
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
