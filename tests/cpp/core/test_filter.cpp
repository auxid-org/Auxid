// Auxid: The Rigid C++ Platform.
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// SPDX-License-Identifier: Apache-2.0 OR MIT
// This source code is licensed under the Apache License, Version 2.0, or the MIT License, at your option.
// Copies of both licenses are in the LICENSE-APACHE and LICENSE-MIT files at the root of this project.

#include <auxid/macros.hpp>

import auxid;
import auxid.test;

using namespace au;

namespace
{
  struct TestFilterBlock final : test::Block
  {
    [[nodiscard]] auto get_name() const -> const char * override
    {
      return "core::test_filter";
    }

    auto declare_tests() -> void override
    {
      add_test("AUXID_TEST", [this]() -> bool { return test_variable(); });
    }

    auto test_variable() -> bool
    {
      const auto before = env::find("AUXID_TEST");
      const auto with = [](StringView wanted, const char *name) -> bool {
        // SAFETY: tests run one after the other, on this thread.
        AU_UNSAFE return env::set("AUXID_TEST", wanted).is_ok() && test::impl::is_wanted("os::env", name);
      };
      const bool ok = check(with("env", "set"), "a part of the block") && check(with("env::se", "set"), "over both") &&
                      check(with("nothing,::set", "set"), "the second of two") && check(with(",", "set"), "no names") &&
                      check_not(with("unset", "set"), "another test") && check_not(with("nothing", "set"), "no test");
      // SAFETY: as above.
      AU_UNSAFE const bool restored =
          before.has_value() ? env::set("AUXID_TEST", *before).is_ok() : env::unset("AUXID_TEST").is_ok();
      return ok && check(restored, "restored") && check(before.has_value() || test::impl::is_wanted("a", "b"), "all");
    }
  };

  // SAFETY: only adds to a list that is made when it is first used, so the order of globals does not matter.
  AU_UNSAFE const test::AutoRegister<TestFilterBlock> _registered;
} // namespace
