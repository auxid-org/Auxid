// Auxid: The Rigid C++ Platform.
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// SPDX-License-Identifier: Apache-2.0 OR MIT
// This source code is licensed under the Apache License, Version 2.0, or the MIT License, at your option.
// Copies of both licenses are in the LICENSE-APACHE and LICENSE-MIT files at the root of this project.

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string.h>
#include <type_traits>

import auxid;
import auxid.test;

using namespace au;

namespace
{
  struct HeapBlock final : test::Block
  {
    [[nodiscard]] auto get_name() const -> const char * override
    {
      return "memory::heap";
    }

    auto declare_tests() -> void override
    {
      add_test("alloc_free", [this] { return alloc_free(); });
      add_test("aligned_alloc", [this] { return aligned_alloc_(); });
      add_test("static_calls_and_one_arg_free", [this] { return static_calls_and_one_arg_free(); });
      add_test("over_aligned_realloc_keeps_alignment", [this] { return over_aligned_realloc(); });
      add_test("free_c_library_memory", [this] { return free_c_library_memory(); });
    }

    // No instance needed: every member is static, and free(ptr) pairs with alloc(size).
    auto static_calls_and_one_arg_free() -> bool
    {
      static_assert(std::is_empty_v<memory::HeapAllocator>);
      static_assert(memory::AllocatorType<memory::HeapAllocator>);

      void *a = memory::HeapAllocator::alloc(200);
      if (!check_not(a == nullptr, "HeapAllocator::alloc(200) != nullptr"))
        return false;
      static_cast<u8 *>(a)[199] = 0x5A;
      memory::HeapAllocator::free(a);

      void *b = memory::HeapAllocator::try_alloc(32);
      if (!check_not(b == nullptr, "HeapAllocator::try_alloc(32) != nullptr"))
        return false;
      b = memory::HeapAllocator::realloc(b, 32, 4096, memory::HeapAllocator::natural_align);
      static_cast<u8 *>(b)[4095] = 0xA5;
      memory::HeapAllocator::free(b);

      memory::HeapAllocator::free(nullptr);
      return true;
    }

    // Memory the C library allocates must go back through free() in the program that
    // links Auxid. On macOS an rpmalloc malloc/free override only replaced the calls made
    // from this binary, so free() here received system-malloc memory and crashed.
    auto free_c_library_memory() -> bool
    {
#if defined(_WIN32)
      char *copy = _strdup("auxid");
#else
      char *copy = strdup("auxid");
#endif
      if (!check_not(copy == nullptr, "strdup != nullptr"))
        return false;
      const bool same = std::strcmp(copy, "auxid") == 0;
      std::free(copy);
      return check(same, "strdup copied the text");
    }

    // Over-aligned blocks go through the aligned path of the system allocator; they must
    // keep their alignment and contents across realloc and be freed with their alignment.
    auto over_aligned_realloc() -> bool
    {
      constexpr usize align = 256;
      auto *p = static_cast<u8 *>(memory::HeapAllocator::alloc(100, align));
      for (usize i = 0; i < 100; ++i)
        p[i] = static_cast<u8>(i);
      p = static_cast<u8 *>(memory::HeapAllocator::realloc(p, 100, 5000, align));
      bool intact = (reinterpret_cast<uintptr_t>(p) % align) == 0;
      for (usize i = 0; i < 100; ++i)
        intact = intact && p[i] == static_cast<u8>(i);
      p[4999] = 1;
      memory::HeapAllocator::free(p, 5000, align);
      return check(intact, "realloc kept 256-byte alignment and the first 100 bytes");
    }

    auto alloc_free() -> bool
    {
      memory::HeapAllocator heap;
      void *ptr = heap.alloc(128);
      if (!check_not(ptr == nullptr, "alloc(128) != nullptr"))
        return false;

      u8 *bytes = static_cast<u8 *>(ptr);
      bytes[0] = 0xFF;
      bytes[127] = 0xAA;

      heap.free(ptr, 128, memory::HeapAllocator::natural_align);
      return true;
    }

    auto aligned_alloc_() -> bool
    {
      memory::HeapAllocator heap;
      void *ptr = heap.alloc(64, 64);
      if (!check_not(ptr == nullptr, "alloc(64, 64) != nullptr"))
        return false;

      uintptr_t addr = reinterpret_cast<uintptr_t>(ptr);
      bool aligned = (addr % 64) == 0;

      heap.free(ptr, 64, 64);
      return check(aligned, "alloc(64, 64) is 64-byte aligned");
    }
  };

  const test::AutoRegister<HeapBlock> _registered;
} // namespace
