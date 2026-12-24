// Auxid: The Rigid C++ Platform.
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// SPDX-License-Identifier: Apache-2.0 OR MIT
// This source code is licensed under the Apache License, Version 2.0, or the MIT License, at your option.
// Copies of both licenses are in the LICENSE-APACHE and LICENSE-MIT files at the root of this project.

#include <bit>
#include <cstddef>

import auxid;
import auxid.test;

using namespace au;
using namespace au::literals;

namespace
{
  // The layout UEFI headers declare (EFI_GUID), which Guid must match.
  struct EfiGuid
  {
    u32 Data1;
    u16 Data2;
    u16 Data3;
    u8 Data4[8];
  };

  static_assert(sizeof(Guid) == sizeof(EfiGuid) && alignof(Guid) == alignof(EfiGuid));
  static_assert(offsetof(Guid, data1) == offsetof(EfiGuid, Data1));
  static_assert(offsetof(Guid, data2) == offsetof(EfiGuid, Data2));
  static_assert(offsetof(Guid, data3) == offsetof(EfiGuid, Data3));
  static_assert(offsetof(Guid, data4) == offsetof(EfiGuid, Data4));

  // EFI_LOADED_IMAGE_PROTOCOL_GUID, as UEFI headers spell it and as text.
  constexpr Guid LOADED_IMAGE{0x5B1B31A1, 0x9562, 0x11D2, {0x8E, 0x3F, 0x00, 0xA0, 0xC9, 0x69, 0x72, 0x3B}};
  static_assert("5b1b31a1-9562-11d2-8e3f-00a0c969723b"_guid == LOADED_IMAGE);
  static_assert("{5B1B31A1-9562-11D2-8E3F-00A0C969723B}"_guid == LOADED_IMAGE);
  static_assert(Guid::parse(StringView("5b1b31a1-9562-11d2-8e3f-00a0c969723b", Guid::STRING_LENGTH)).is_some());
  static_assert(Guid{}.is_nil() && Guid::nil() == Guid{} && !LOADED_IMAGE.is_nil());

  struct GuidBlock final : test::Block
  {
    [[nodiscard]] auto get_name() const -> const char * override
    {
      return "containers::guid";
    }

    auto declare_tests() -> void override
    {
      add_test("efi_interop", [this] { return efi_interop(); });
      add_test("parse", [this] { return parse(); });
      add_test("rejects_malformed", [this] { return rejects_malformed(); });
      add_test("bytes", [this] { return bytes(); });
      add_test("text", [this] { return text(); });
      add_test("ordering", [this] { return ordering(); });
      add_test("generate", [this] { return generate(); });
      add_test("hash_map_key", [this] { return hash_map_key(); });
    }

    auto efi_interop() -> bool
    {
      const EfiGuid efi = std::bit_cast<EfiGuid>(LOADED_IMAGE);
      const Guid back = std::bit_cast<Guid>(efi);
      return check(efi.Data1 == 0x5B1B31A1 && efi.Data2 == 0x9562 && efi.Data3 == 0x11D2, "fields line up") &&
             check(efi.Data4[0] == 0x8E && efi.Data4[7] == 0x3B, "Data4 lines up") &&
             check(back == LOADED_IMAGE, "round trip through EFI_GUID");
    }

    auto parse() -> bool
    {
      const Option<Guid> lower = Guid::parse("5b1b31a1-9562-11d2-8e3f-00a0c969723b");
      const Option<Guid> upper = Guid::parse("5B1B31A1-9562-11D2-8E3F-00A0C969723B");
      const Option<Guid> braced = Guid::parse("{5b1b31a1-9562-11d2-8e3f-00a0c969723b}");
      return check(lower.is_some() && *lower == LOADED_IMAGE, "lowercase") &&
             check(upper.is_some() && *upper == LOADED_IMAGE, "uppercase") &&
             check(braced.is_some() && *braced == LOADED_IMAGE, "braced") &&
             check(Guid::parse("00000000-0000-0000-0000-000000000000").is_some(), "nil text");
    }

    auto rejects_malformed() -> bool
    {
      return check(Guid::parse("").is_none(), "empty") &&
             check(Guid::parse("5b1b31a1-9562-11d2-8e3f-00a0c969723").is_none(), "too short") &&
             check(Guid::parse("5b1b31a1-9562-11d2-8e3f-00a0c969723b0").is_none(), "too long") &&
             check(Guid::parse("5b1b31a1x9562-11d2-8e3f-00a0c969723b").is_none(), "missing dash") &&
             check(Guid::parse("5b1b31a1-9562-11d2-8e3f00-a0c969723b").is_none(), "dash moved") &&
             check(Guid::parse("5b1b31g1-9562-11d2-8e3f-00a0c969723b").is_none(), "not hex") &&
             check(Guid::parse("{5b1b31a1-9562-11d2-8e3f-00a0c969723b").is_none(), "open brace only") &&
             check(Guid::parse("(5b1b31a1-9562-11d2-8e3f-00a0c969723b)").is_none(), "wrong brackets");
    }

    auto bytes() -> bool
    {
      u8 out[16] = {};
      LOADED_IMAGE.to_bytes(out);
      const u8 expected[16] = {0x5B, 0x1B, 0x31, 0xA1, 0x95, 0x62, 0x11, 0xD2,
                               0x8E, 0x3F, 0x00, 0xA0, 0xC9, 0x69, 0x72, 0x3B};
      bool same = true;
      for (usize i = 0; i < 16; ++i)
      {
        same = same && out[i] == expected[i];
      }
      return check(same, "to_bytes is RFC 9562 (big-endian) order") &&
             check(Guid::from_bytes(expected) == LOADED_IMAGE, "from_bytes reverses it");
    }

    auto text() -> bool
    {
      const Guid upper = "5B1B31A1-9562-11D2-8E3F-00A0C969723B"_guid;
      return check_eq(upper.to_string(), "5b1b31a1-9562-11d2-8e3f-00a0c969723b", "to_string is lowercase") &&
             check_eq(String::format("[{}]", LOADED_IMAGE), "[5b1b31a1-9562-11d2-8e3f-00a0c969723b]", "formats") &&
             check_eq(String::format("{:>38}", Guid{}), "  00000000-0000-0000-0000-000000000000",
                      "width and alignment") &&
             check(*Guid::parse(LOADED_IMAGE.to_string()) == LOADED_IMAGE, "parse(to_string()) round trip");
    }

    auto ordering() -> bool
    {
      const Guid a = "00000001-ffff-ffff-ffff-ffffffffffff"_guid;
      const Guid b = "00000002-0000-0000-0000-000000000000"_guid;
      const Guid c = "00000002-0000-0000-0000-000000000001"_guid;
      return check(a < b && b < c && a < c, "orders like the text form") && check(a != b, "inequality") &&
             check(Guid{} < a, "nil sorts first");
    }

    auto generate() -> bool
    {
      const Guid a = Guid::generate();
      const Guid b = Guid::generate();
      return check(a != b, "two generated Guids differ") && check(!a.is_nil(), "not nil") &&
             check(a.version() == 4 && b.version() == 4, "version 4") &&
             check((a.data4[0] & 0xC0) == 0x80 && (b.data4[0] & 0xC0) == 0x80, "RFC 9562 variant") &&
             check(Guid::parse(a.to_string()).is_some(), "text form parses");
    }

    auto hash_map_key() -> bool
    {
      HashMap<Guid, i32> map;
      map.insert_or_assign(LOADED_IMAGE, 1);
      map.insert_or_assign(Guid{}, 2);
      for (i32 i = 0; i < 100; ++i)
      {
        map.insert_or_assign(Guid::generate(), i);
      }
      const i32 *found = map.find(LOADED_IMAGE);
      return check_eq(map.size(), usize{102}, "102 distinct keys") && check(found && *found == 1, "lookup by Guid");
    }
  };

  const test::AutoRegister<GuidBlock> _registered;
} // namespace
