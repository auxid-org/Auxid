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
  usize g_sum = 0;
}

AU_FUZZ_TARGET(bytes)
{
  for (const u8 b : bytes)
    g_sum += b;
}

namespace
{
  struct FuzzTargetBlock final : test::Block
  {
    [[nodiscard]] auto get_name() const -> const char * override
    {
      return "core::fuzz_target";
    }

    auto declare_tests() -> void override
    {
      add_test("gets_the_bytes", [this] {
        const u8 bytes[] = {1, 2, 3};
        // SAFETY: three bytes, and none.
        AU_UNSAFE const int code = LLVMFuzzerTestOneInput(bytes, 3) + LLVMFuzzerTestOneInput(nullptr, 0);
        return check_eq(code, 0, "always zero") && check_eq(g_sum, 6u, "the sum of the bytes");
      });
    }
  };

  const test::AutoRegister<FuzzTargetBlock> _registered;
} // namespace
