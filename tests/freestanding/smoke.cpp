// Auxid: The Rigid C++ Platform.
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// SPDX-License-Identifier: Apache-2.0 OR MIT
// This source code is licensed under the Apache License, Version 2.0, or the MIT License, at your option.
// Copies of both licenses are in the LICENSE-APACHE and LICENSE-MIT files at the root of this project.

// Exercises libauxid-core the way a kernel would: built with -ffreestanding, no hosted
// headers, nothing but the hooks underneath. FreestandingSymbols checks this object links
// against nothing else; runner.c supplies the hooks and runs it.

#include <auxid/macros.hpp>

#include <new>

import auxid;

using namespace au;

static_assert(build::IS_FREESTANDING, "smoke.cpp must be built against libauxid-core");

namespace
{
  u32 g_failures = 0;

  auto check(bool ok) -> void
  {
    if (!ok)
      ++g_failures;
  }

  auto parse_digit(char c) -> Result<i32>
  {
    if (c < '0' || c > '9')
      return fail(Error(ErrorDomain::Parse, 22, String("not a digit")));
    return static_cast<i32>(c - '0');
  }

  auto sum_digits(StringView text) -> Result<i32>
  {
    i32 sum = 0;
    for (const char c : text)
    {
      AU_TRY_VAR(digit, parse_digit(c));
      sum += digit;
    }
    return sum;
  }

  auto results_and_errors() -> void
  {
    check(sum_digits("1234").unwrap() == 10);

    auto bad = sum_digits("12x");
    check(bad.is_err());
    check(bad.unwrap_err().describe() == StringView("parse/22: not a digit"));

    Error negative(ErrorDomain::Os, -5);
    check(negative.describe() == StringView("os/-5"));

    auto chained = Error(ErrorDomain::Fs, 2, String("open")).ctx("loading config");
    check(chained.describe() == StringView("fs/2: loading config: open"));
  }

  auto strings() -> void
  {
    const StringView suffix(" mode, long enough to leave the inline buffer");
    String text("kernel");
    text.append(suffix);
    check(text.substr(0, 6) == StringView("kernel"));
    check(text.size() == 6 + suffix.size());
    check(text.clone() == text);

    const auto bytes = text.substr(0, 6);
    check(bytes == StringView("kernel"));

    Option<String> maybe{};
    check(!maybe.has_value());
    maybe = String("set");
    check(maybe.has_value() && *maybe == StringView("set"));
  }

  auto vectors() -> void
  {
    CompactVec<u64> values;
    for (u64 i = 0; i < 1000; ++i)
      values.push_back(i * i);
    check(values.size() == 1000);
    check(values[999] == 999 * 999);

    TinyVec<i32> small;
    small.push_back(7);
    small.pop_back();
    check(small.empty());
  }

  auto hash_tables() -> void
  {
    HashMap<u32, String> names;
    for (u32 i = 0; i < 300; ++i)
      check(names.insert(i, String("value")));
    check(names.size() == 300);
    check(names.contains(42));
    check(names.erase(42));
    check(!names.contains(42));

    HashMap<u32, u32> seeded(16, 0x1234);
    check(seeded.seed() == 0x1234);

    HashSet<StringView> words;
    check(words.insert("alpha"));
    check(!words.insert("alpha"));
    check(words.contains("alpha"));

    check(containers::hash_bytes("abc", 3, 1) == containers::hash_bytes("abc", 3, 1));
  }

  auto slot_maps_and_queues() -> void
  {
    SlotMap<i32> slots;
    auto a = slots.insert(10);
    auto b = slots.insert(20);
    check(slots.erase(a));
    check(!slots.contains(a));
    check(*slots.get(b) == 20);

    containers::SpscQueue<u32, 8> queue;
    check(queue.push(5));
    u32 out = 0;
    check(queue.pop(out) && out == 5);
  }

  struct Node : memory::RefCounted
  {
    i32 value = 0;
  };

  auto memory_types() -> void
  {
    auto box = make_box<i32>(41);
    *box += 1;
    check(*box == 42);

    auto shared = make_arc<i32>(7);
    auto copy = shared;
    check(*copy == 7);

    auto node = make_intrusive_arc<Node>();
    node->value = 3;
    auto other = node;
    check(other->value == 3);

    alignas(16) static u8 buffer[4096];
    memory::ArenaAllocator arena;
    arena.init(buffer, sizeof(buffer));
    {
      using ArenaRef = memory::AllocatorRef<memory::ArenaAllocator>;
      ArenaRef ref(arena);
      CompactVec<i32, ArenaRef> ids(ref);
      BasicString<ArenaRef> name(StringView("arena"), ref);
      ids.push_back(1);
      check(name == StringView("arena"));
    }
    arena.clear();

    void *raw = memory::HeapAllocator::alloc(100, 64);
    check((reinterpret_cast<usize>(raw) & 63) == 0);
    memory::HeapAllocator::free(raw, 100, 64);
  }
} // namespace

extern "C" auto auxid_core_smoke() -> u32
{
  results_and_errors();
  strings();
  vectors();
  hash_tables();
  slot_maps_and_queues();
  memory_types();
  return g_failures;
}
