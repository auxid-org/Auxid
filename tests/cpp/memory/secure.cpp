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
  struct SecureBlock final : test::Block
  {
    [[nodiscard]] auto get_name() const -> const char * override
    {
      return "memory::secure";
    }

    auto declare_tests() -> void override
    {
      add_test("constant_time_equal", [this] { return constant_time_equal(); });
      add_test("secure_zero", [this] { return secure_zero(); });
    }

    auto constant_time_equal() -> bool
    {
      u8 a[32] = {};
      u8 b[32] = {};
      for (u8 i = 0; i < 32; ++i)
        a[i] = b[i] = static_cast<u8>(i * 37);
      if (!check(memory::constant_time_equal(a, b, 32), "equal blocks"))
        return false;
      for (usize at : {usize{0}, usize{17}, usize{31}})
      {
        b[at] ^= 0x01;
        if (!check(!memory::constant_time_equal(a, b, 32), "one bit differs"))
          return false;
        b[at] ^= 0x01;
      }
      return check(memory::constant_time_equal(a, b, 0), "zero bytes are equal") &&
             check(memory::constant_time_equal(a, b, 16), "a prefix");
    }

    auto secure_zero() -> bool
    {
      u8 key[24];
      for (u8 &k : key)
        k = 0xA5;
      memory::secure_zero(key + 4, 16);
      bool ok = true;
      for (usize i = 0; i < 24; ++i)
        ok = ok && key[i] == ((i >= 4 && i < 20) ? 0 : 0xA5);
      return check(ok, "zeroes exactly the range");
    }
  };

  const test::AutoRegister<SecureBlock> _registered;
} // namespace
