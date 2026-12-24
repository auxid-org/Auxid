// Auxid: The Rigid C++ Platform.
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// SPDX-License-Identifier: Apache-2.0 OR MIT
// This source code is licensed under the Apache License, Version 2.0, or the MIT License, at your option.
// Copies of both licenses are in the LICENSE-APACHE and LICENSE-MIT files at the root of this project.

#include <auxid/macros.hpp>
#include <limits>
#include <type_traits>

import auxid;
import auxid.test;

using namespace au;

namespace
{
  template<typename T> auto is(const Result<T> &r, T value) -> bool
  {
    return r.is_ok() && r.unwrap() == value;
  }

  template<typename T> auto fails(const Result<T> &r) -> bool
  {
    return r.is_err() && r.unwrap_err().domain == ErrorDomain::Arithmetic;
  }

  struct ArithmeticBlock final : test::Block
  {
    [[nodiscard]] auto get_name() const -> const char * override
    {
      return "core::arithmetic";
    }

    auto declare_tests() -> void override
    {
      add_test("every_pair_of_bytes", [this] { return every_pair(); });
      add_test("limits", [this] { return limits(); });
      add_test("casts", [this] { return casts(); });
      add_test("error", [this] { return error(); });
      add_test("numbers_in_texts", [this] { return numbers_in_texts(); });
    }

    auto numbers_in_texts() -> bool
    {
      const auto wrong = [](const auto &r) -> bool {
        return r.is_err() && r.unwrap_err().domain == ErrorDomain::Parse;
      };
      for (i32 i = -1000; i <= 1000; ++i)
      {
        const String text = String::format("{}", i);
        const auto small = parse_int<i8>(text);
        const auto byte = parse_int<u8>(text);
        if (!is(parse_int<i32>(text), i) || (i >= -128 && i <= 127 ? !is(small, static_cast<i8>(i)) : !fails(small)))
          return check(false, "every small number");
        if (i < 0 ? !wrong(byte) : i <= 255 ? !is(byte, static_cast<u8>(i)) : !fails(byte))
          return check(false, "every small number without a sign");
      }
      for (const StringView text :
           {"", "-", "+1", " 1", "1 ", "1.5", "0x10", "--1", "1-", "a", "99999999999999999999x"})
        if (!wrong(parse_int<i64>(text)))
          return check(false, "not a number");
      return check(is(parse_int<i64>("-9223372036854775808"), std::numeric_limits<i64>::min()), "the smallest") &&
             check(is(parse_int<i64>("9223372036854775807"), std::numeric_limits<i64>::max()), "the largest") &&
             check(fails(parse_int<i64>("9223372036854775808")) && fails(parse_int<i64>("-9223372036854775809")),
                   "one too many") &&
             check(is(parse_int<u64>("18446744073709551615"), std::numeric_limits<u64>::max()), "the largest u64") &&
             check(fails(parse_int<u64>("18446744073709551616")), "too large for u64") &&
             check(is(parse_int<u32>("fF", 16), 255u) && is(parse_int<u32>("101", 2), 5u), "other bases") &&
             check(wrong(parse_int<u32>("12", 2)), "a digit that the base does not have") &&
             check(is(parse_digits<i64>("007"), i64{7}) && is(parse_digits<u32>("ff", 16), 255u), "digits") &&
             check(wrong(parse_digits<i64>("-0")) && wrong(parse_digits<i64>("-7")) && wrong(parse_digits<i64>("+7")) &&
                       wrong(parse_digits<i64>("")) && fails(parse_digits<i64>("9223372036854775808")),
                   "digits only");
    }

    template<typename T, typename U> auto pairs() -> bool
    {
      const auto fits = [](i32 x) -> bool {
        return x >= std::numeric_limits<T>::min() && x <= std::numeric_limits<T>::max();
      };
      const auto same = [&](const Result<T> &r, i32 x) -> bool {
        return fits(x) ? is(r, static_cast<T>(x)) : fails(r);
      };
      for (i32 a = std::numeric_limits<T>::min(); a <= std::numeric_limits<T>::max(); ++a)
        for (i32 b = std::numeric_limits<U>::min(); b <= std::numeric_limits<U>::max(); ++b)
        {
          const T x = static_cast<T>(a);
          const U y = static_cast<U>(b);
          if (!same(checked_add(x, y), a + b) || !same(checked_sub(x, y), a - b) || !same(checked_mul(x, y), a * b))
            return false;
          const bool divides = b != 0 && fits(b);
          if (divides ? !same(checked_div(x, y), a / b) || !same(checked_rem(x, y), a % b)
                      : !fails(checked_div(x, y)) || !fails(checked_rem(x, y)))
            return false;
        }
      return true;
    }

    auto every_pair() -> bool
    {
      return check(pairs<i8, i8>(), "i8 and i8") && check(pairs<u8, u8>(), "u8 and u8") &&
             check(pairs<i8, u8>(), "i8 and u8") && check(pairs<u8, i8>(), "u8 and i8");
    }

    auto limits() -> bool
    {
      constexpr i64 least = std::numeric_limits<i64>::min();
      constexpr u64 most = std::numeric_limits<u64>::max();
      static_assert(std::is_same_v<decltype(checked_add(u32{1}, i64{1})), Result<u32>>);
      return check(fails(checked_div(least, -1)), "the least number divided by -1") &&
             check(is(checked_rem(least, -1), i64{0}), "its remainder") && check(fails(checked_sub(least, 1)), "sub") &&
             check(fails(checked_add(most, 1)) && is(checked_add(most, -1), most - 1), "add") &&
             check(fails(checked_mul(u32{65536}, usize{65536})), "mul") &&
             check(is(checked_add(u32{5}, i64{-5}), u32{0}), "mixed types");
    }

    auto casts() -> bool
    {
      constexpr f64 nan = std::numeric_limits<f64>::quiet_NaN();
      constexpr f64 infinite = std::numeric_limits<f64>::infinity();
      return check(is(checked_cast<u8>(255), u8{255}) && fails(checked_cast<u8>(256)) && fails(checked_cast<u8>(-1)),
                   "to u8") &&
             check(is(checked_cast<i32>(-2.9), -2) && is(checked_cast<u32>(-0.5), u32{0}), "drops the fraction") &&
             check(fails(checked_cast<u32>(-1.0)) && fails(checked_cast<i32>(nan)) &&
                       fails(checked_cast<u64>(infinite)),
                   "not a number of that type") &&
             check(is(checked_cast<i32>(2147483647.0), 2147483647) && fails(checked_cast<i32>(2147483648.0)) &&
                       is(checked_cast<i32>(-2147483648.0), std::numeric_limits<i32>::min()),
                   "the ends of i32") &&
             check(fails(checked_cast<i64>(9223372036854775808.0)) &&
                       fails(checked_cast<u64>(18446744073709551616.0f)) &&
                       is(checked_cast<i64>(-9223372036854775808.0), std::numeric_limits<i64>::min()),
                   "the ends of i64 and u64");
    }

    auto error() -> bool
    {
      const auto bytes = [](u32 count) -> Result<u32> { return AU_TRY(checked_mul(count, 16)); };
      return check(is(bytes(2), u32{32}), "passes on a value") &&
             check(bytes(1u << 30).unwrap_err().describe() == "arithmetic/0", "says what it is");
    }
  };

  const test::AutoRegister<ArithmeticBlock> _registered;
} // namespace
