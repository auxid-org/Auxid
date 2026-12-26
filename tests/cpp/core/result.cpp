// Auxid: The Rigid C++ Platform.
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// SPDX-License-Identifier: Apache-2.0 OR MIT
// This source code is licensed under the Apache License, Version 2.0, or the MIT License, at your option.
// Copies of both licenses are in the LICENSE-APACHE and LICENSE-MIT files at the root of this project.

#include <auxid/macros.hpp>

#include <utility>
#include <version>

#if defined(__cpp_lib_expected)
#  include <expected>
#endif

import auxid;
import auxid.test;

using namespace au;

namespace
{
  struct CopyTracker
  {
    i32 copies = 0;
    i32 moves = 0;

    CopyTracker() = default;

    CopyTracker(const CopyTracker &o) : copies(o.copies + 1), moves(o.moves)
    {
    }

    CopyTracker(CopyTracker &&o) noexcept : copies(o.copies), moves(o.moves + 1)
    {
    }

    auto operator=(const CopyTracker &o) -> CopyTracker &
    {
      copies = o.copies + 1;
      moves = o.moves;
      return *this;
    }

    auto operator=(CopyTracker &&o) noexcept -> CopyTracker &
    {
      copies = o.copies;
      moves = o.moves + 1;
      return *this;
    }
  };

  auto tracked_inner_fail() -> ResultT<i32, CopyTracker>
  {
    return fail(CopyTracker{});
  }

  auto tracked_outer_propagates() -> ResultT<f32, CopyTracker>
  {
    auto v = AU_TRY(tracked_inner_fail());
    return static_cast<f32>(v);
  }

  auto half(i32 x) -> Result<i32>
  {
    if (x % 2 != 0)
      return fail("odd");
    return x / 2;
  }

  auto label(i32 x) -> Result<String>
  {
    if (x < 0)
      return fail("negative");
    return String("a label that is too long for the inline buffer");
  }

  // An else can follow AU_TRY_DISCARD.
  auto discard_in_if(bool first) -> Result<void>
  {
    if (first)
      AU_TRY_DISCARD(Result<i32>(1));
    else
      AU_TRY_DISCARD(Result<i32>(fail("second")));
    return {};
  }

  // AU_TRY as an initial value, an argument, a condition, inside itself and with a member call.
  auto try_everywhere(i32 x) -> Result<i32>
  {
    const i32 first = AU_TRY(half(x));
    if (AU_TRY(half(first)) > 100)
      return fail("too big");
    const i32 length = static_cast<i32>(AU_TRY(label(x)).size());
    return first + AU_TRY(half(AU_TRY(half(x)))) + length;
  }

  struct ResultBlock final : test::Block
  {
    [[nodiscard]] auto get_name() const -> const char * override
    {
      return "core::result";
    }

    auto declare_tests() -> void override
    {
      add_test("discard_before_else", [this] {
        return check(discard_in_if(true).is_ok() && discard_in_if(false).is_err(), "the right branch ran");
      });
      add_test("ok", [this] { return ok(); });
      add_test("err", [this] { return err(); });
      add_test("error_type", [this] { return error_type(); });
      add_test("error_format", [this] { return error_format(); });
      add_test("error_status", [this] { return error_status(); });
      add_test("void_result", [this] { return void_result(); });
#if defined(__cpp_lib_expected)
      add_test("std_expected_ok", [this] { return std_expected_ok(); });
      add_test("std_expected_err", [this] { return std_expected_err(); });
      add_test("std_expected_void", [this] { return std_expected_void(); });
#endif
      add_test("error_propagation_moves", [this] { return error_propagation_moves(); });
      add_test("void_result_copies", [this] { return void_result_copies(); });
      add_test("try_is_an_expression", [this] { return try_is_an_expression(); });
    }

    auto error_propagation_moves() -> bool
    {
      // AU_TRY must MOVE the error through every propagation hop; with the
      // default E = String, a copy here is a heap allocation per hop.
      auto res = tracked_outer_propagates();
      if (!check(res.is_err(), "propagated result is_err"))
        return false;
      return check_eq(res.unwrap_err().copies, 0, "error was never copied during propagation") &&
             check(res.unwrap_err().moves >= 1, "error was moved");
    }

    auto try_is_an_expression() -> bool
    {
      const auto good = try_everywhere(8);
      if (!check(good.is_ok(), "every step succeeds"))
        return false;
      const auto second_step = try_everywhere(6); // 6 / 2 is odd.
      const auto first_step = try_everywhere(7);
      const auto big = try_everywhere(1000);
      return check_eq(good.unwrap(), 4 + 2 + 46, "value") && check(first_step.is_err(), "first step fails") &&
             check(second_step.is_err(), "nested step fails") &&
             check_eq(big.unwrap_err().describe(), "too big", "its own error");
    }

    auto void_result_copies() -> bool
    {
      ResultT<void, String> src = fail("void-copy");
      ResultT<void, String> copied = src;
      if (!check(copied.is_err(), "copy-constructed is_err"))
        return false;
      if (!check_eq(copied.unwrap_err(), "void-copy", "copied error matches"))
        return false;

      ResultT<void, String> assigned;
      assigned = src;
      if (!check(assigned.is_err(), "copy-assigned is_err"))
        return false;
      if (!check_eq(assigned.unwrap_err(), "void-copy", "assigned error matches"))
        return false;

      ResultT<void, String> ok_state;
      src = ok_state;
      return check(src.is_ok(), "ok copy-assigned over err");
    }

    auto ok() -> bool
    {
      Result<i32> res = 42;
      return check(res.is_ok(), "res.is_ok()") && check_not(res.is_err(), "!res.is_err()") &&
             check_eq(res.unwrap(), 42, "res.unwrap() == 42");
    }

    auto err() -> bool
    {
      Result<i32> res = fail("Memory allocation failed");
      return check(res.is_err(), "res.is_err()") && check_not(res.is_ok(), "!res.is_ok()") &&
             check_eq(res.unwrap_err().describe(), "Memory allocation failed", "unwrap_err matches");
    }

    auto error_type() -> bool
    {
      Result<i32> res = fail("plain message");
      if (!check(res.is_err(), "fail() is_err"))
        return false;
      const Error &e = res.unwrap_err();
      if (!check(e.domain == ErrorDomain::Generic && e.code == 0, "bare fail() is Generic/0"))
        return false;
      if (!check_eq(e.describe(), "plain message", "Generic describe is just the message"))
        return false;

      if (!check_eq(Error::os(2).describe(), "os/2", "message-free describe is domain/code"))
        return false;

      auto chained = Error(ErrorDomain::Fs, 2, String("open: no such file")).ctx("loading config");
      if (!check(chained.domain == ErrorDomain::Fs && chained.code == 2, "ctx preserves domain and code"))
        return false;
      return check_eq(chained.describe(), "fs/2: loading config: open: no such file", "ctx chains outermost-first");
    }

    auto error_format() -> bool
    {
      if (!check_eq(String::format("{}", Error("plain message")), "plain message", "Generic formats as the message"))
        return false;
      if (!check_eq(String::format("{}", Error::os(2)), "os/2", "message-free formats as domain/code"))
        return false;

      Result<i32> inner = fail("open: no such file");
      Result<i32> outer = fail("loading config: {}", inner.unwrap_err());
      return check_eq(outer.unwrap_err().describe(), "loading config: open: no such file",
                      "fail() takes an Error argument");
    }

    // Every error has a number for the caller, wherever it comes from.
    auto error_status() -> bool
    {
#if AU_PLATFORM_WASM
      constexpr i32 MISSING_FILE = 44; // WASI has its own numbers.
#else
      constexpr i32 MISSING_FILE = 2;
#endif
      const Result<i32> missing = fail(Status::NotFound, "no device {:04x}", 0x9FB);
      const Result<i32> plain = fail(Status::Timeout, "a {brace} stays");
      return check(missing.unwrap_err().status() == Status::NotFound, "the number stays") &&
             check_eq(missing.unwrap_err().describe(), "not_found: no device 09fb", "name and text") &&
             check_eq(plain.unwrap_err().describe(), "timeout: a {brace} stays", "without arguments") &&
             check_eq(Error::with_status(static_cast<Status>(100), "odd").describe(), "status/100: odd",
                      "a number of a package") &&
             check(Error("text only").status() == Status::Failed, "no number") &&
             check(Error(ErrorDomain::Status, 0).status() == Status::Failed, "an error is never Ok") &&
             check(Error::out_of_memory().status() == Status::OutOfMemory, "memory") &&
             check(Error::arithmetic().status() == Status::LimitExceeded, "arithmetic") &&
             check(parse_int<i32>("x").unwrap_err().status() == Status::ParseError, "a number that is none") &&
             check(Error::os(MISSING_FILE).status() == Status::NotFound, "the system's number of a missing file") &&
             check(Error::os(-1).status() == Status::IoError, "an unknown number of the system") &&
             check(filesystem::read_file("there/is/no/such/file").unwrap_err().status() == Status::NotFound,
                   "a missing file");
    }

    auto void_result() -> bool
    {
      ResultT<void, String> res;
      if (!check(res.is_ok(), "default ResultT<void> is_ok"))
        return false;

      ResultT<void, String> errr = fail("Void operation failed");
      return check(errr.is_err(), "fail-constructed is_err") &&
             check_eq(errr.unwrap_err(), "Void operation failed", "unwrap_err matches");
    }

#if defined(__cpp_lib_expected)
    auto std_expected_ok() -> bool
    {
      // ResultT<T, E> round-trips with std::expected<T, E> for matching E;
      // pinned to String here since the Result<T> default is now Error.
      std::expected<i32, String> from_std{42};
      ResultT<i32, String> ours = from_std;
      if (!check(ours.is_ok(), "ours.is_ok()"))
        return false;
      if (!check_eq(ours.unwrap(), 42, "ours.unwrap() == 42"))
        return false;

      std::expected<i32, String> back_to_std = ours;
      return check(back_to_std.has_value(), "back_to_std.has_value()") &&
             check_eq(*back_to_std, 42, "*back_to_std == 42");
    }

    auto std_expected_err() -> bool
    {
      std::expected<i32, String> err_from_std{std::unexpect, String("boom")};
      ResultT<i32, String> ours = err_from_std;
      if (!check(ours.is_err(), "ours.is_err()"))
        return false;
      if (!check_eq(ours.unwrap_err(), "boom", "ours.unwrap_err() == \"boom\""))
        return false;

      std::expected<i32, String> back_to_std = ours;
      return check_not(back_to_std.has_value(), "!back_to_std.has_value()") &&
             check_eq(back_to_std.error(), "boom", "back_to_std.error() == \"boom\"");
    }

    auto std_expected_void() -> bool
    {
      std::expected<void, String> ok_std;
      ResultT<void, String> ours_ok = ok_std;
      if (!check(ours_ok.is_ok(), "ours_ok.is_ok()"))
        return false;

      std::expected<void, String> err_std{std::unexpect, String("void-fail")};
      ResultT<void, String> ours_err = std::move(err_std);
      if (!check(ours_err.is_err(), "ours_err.is_err()"))
        return false;
      if (!check_eq(ours_err.unwrap_err(), "void-fail", "unwrap_err matches"))
        return false;

      std::expected<void, String> back = ours_err;
      return check_not(back.has_value(), "!back.has_value()") &&
             check_eq(back.error(), "void-fail", "back.error() matches");
    }
#endif
  };

  const test::AutoRegister<ResultBlock> _registered;
} // namespace
