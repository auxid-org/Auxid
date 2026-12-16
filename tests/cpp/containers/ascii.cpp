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
  static_assert(ascii::is_digit('7') && !ascii::is_digit('a') && !ascii::is_digit('\xc3'));
  static_assert(ascii::to_upper('q') == 'Q' && ascii::to_lower('Q') == 'q' && ascii::to_lower('\xc3') == '\xc3');
  static_assert(ascii::equal_ignore_case("UEFI", "uefi") && !ascii::equal_ignore_case("uefi", "uef"));
  static_assert(*ascii::digit_value('F') == 15);

  struct AsciiBlock final : test::Block
  {
    [[nodiscard]] auto get_name() const -> const char * override
    {
      return "containers::ascii";
    }

    auto declare_tests() -> void override
    {
      add_test("classes_match_the_c_locale", [this] { return classes_match_the_c_locale(); });
      add_test("case_folding", [this] { return case_folding(); });
      add_test("digit_value", [this] { return digit_value(); });
      add_test("compare_ignore_case", [this] { return compare_ignore_case(); });
      add_test("find_ignore_case", [this] { return find_ignore_case(); });
    }

    // Every class, for every byte, against the C locale's definitions written out by range.
    auto classes_match_the_c_locale() -> bool
    {
      for (i32 b = 0; b < 256; ++b)
      {
        const auto c = static_cast<char>(b);
        const bool digit = b >= '0' && b <= '9';
        const bool upper = b >= 'A' && b <= 'Z';
        const bool lower = b >= 'a' && b <= 'z';
        const bool space = b == ' ' || (b >= 9 && b <= 13);
        const bool print = b >= 0x20 && b <= 0x7e;
        const bool cntrl = b < 0x20 || b == 0x7f;
        const bool xdigit = digit || (b >= 'a' && b <= 'f') || (b >= 'A' && b <= 'F');
        if (ascii::is_digit(c) != digit || ascii::is_upper(c) != upper || ascii::is_lower(c) != lower ||
            ascii::is_alpha(c) != (upper || lower) || ascii::is_alnum(c) != (upper || lower || digit) ||
            ascii::is_space(c) != space || ascii::is_print(c) != print || ascii::is_cntrl(c) != cntrl ||
            ascii::is_graph(c) != (print && b != ' ') || ascii::is_xdigit(c) != xdigit ||
            ascii::is_punct(c) != (print && b != ' ' && !(upper || lower || digit)))
          return check(false, "a class disagrees with the C locale");
      }
      return true;
    }

    auto case_folding() -> bool
    {
      for (i32 b = 0; b < 256; ++b)
      {
        const auto c = static_cast<char>(b);
        const char lower = (b >= 'A' && b <= 'Z') ? static_cast<char>(b + 32) : c;
        const char upper = (b >= 'a' && b <= 'z') ? static_cast<char>(b - 32) : c;
        if (ascii::to_lower(c) != lower || ascii::to_upper(c) != upper)
          return check(false, "folds only A-Z and a-z");
      }
      return true;
    }

    auto digit_value() -> bool
    {
      return check_eq(*ascii::digit_value('0'), u8{0}, "0") && check_eq(*ascii::digit_value('9'), u8{9}, "9") &&
             check_eq(*ascii::digit_value('a'), u8{10}, "a") && check_eq(*ascii::digit_value('Z'), u8{35}, "Z") &&
             check(ascii::digit_value('!').is_none(), "punctuation") &&
             check(ascii::digit_value('\xe9').is_none(), "a high byte");
    }

    auto compare_ignore_case() -> bool
    {
      return check(ascii::compare_ignore_case("abc", "ABD") < 0, "less") &&
             check(ascii::compare_ignore_case("b", "A") > 0, "greater") &&
             check(ascii::compare_ignore_case("Hello", "hELLO") == 0, "equal") &&
             check(ascii::compare_ignore_case("abc", "ABCD") < 0, "a prefix sorts first") &&
             check(ascii::compare_ignore_case("", "") == 0, "both empty") &&
             check(ascii::starts_with_ignore_case("EFI\\Boot", "efi"), "starts with") &&
             check(!ascii::starts_with_ignore_case("EF", "efi"), "prefix longer than text") &&
             check(ascii::ends_with_ignore_case("BOOTX64.EFI", ".efi"), "ends with") &&
             check(!ascii::ends_with_ignore_case("x.ef", ".efi"), "suffix differs");
    }

    auto find_ignore_case() -> bool
    {
      return check_eq(ascii::find_ignore_case("Hello World", "WORLD"), 6u, "found") &&
             check_eq(ascii::find_ignore_case("Hello", "xyz"), StringView::npos, "absent") &&
             check_eq(ascii::find_ignore_case("aAaA", "AA", 1), 1u, "from pos") &&
             check_eq(ascii::find_ignore_case("abc", ""), 0u, "empty needle") &&
             check_eq(ascii::find_ignore_case("ab", "abc"), StringView::npos, "needle longer than text") &&
             check_eq(ascii::find_ignore_case("abc", "c", 4), StringView::npos, "pos past the end");
    }
  };

  const test::AutoRegister<AsciiBlock> _registered;
} // namespace
