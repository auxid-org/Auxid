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

#include <auxid/bytes.hpp>
#include <auxid/kernel.hpp>
#include <auxid/macros.hpp>

#include <new>
#include <type_traits>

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
      auto digit = AU_TRY(parse_digit(c));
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

  // Parsing a boot command line: splitting, trimming and ASCII case folding.
  auto text_parsing() -> void
  {
    usize fields = 0;
    bool found_root = false;
    for (const StringView field : StringView("  console=ttyS0  ROOT=/dev/sda1 quiet ").split_whitespace())
    {
      ++fields;
      const usize eq = field.find('=');
      if (eq != StringView::npos && ascii::equal_ignore_case(field.substr(0, eq), "root"))
        found_root = field.substr(eq + 1) == StringView("/dev/sda1");
    }
    check(fields == 3 && found_root);
    check(StringView("\t value\r\n").trim() == StringView("value"));
    check(ascii::digit_value('f').is_some() && *ascii::digit_value('f') == 15);

    u8 key[16] = {1, 2, 3};
    u8 copy[16] = {1, 2, 3};
    check(memory::constant_time_equal(key, copy, sizeof(key)));
    memory::secure_zero(key, sizeof(key));
    check(!memory::constant_time_equal(key, copy, sizeof(key)) && key[0] == 0 && key[15] == 0);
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

  // String::format needs floating-point registers (see AUXID_HAS_FP_REGISTERS); a kernel built
  // without them still gets everything else.
#if AUXID_HAS_FP_REGISTERS
  auto formatting() -> void
  {
    check(String::format("{} {:>5} {:#x} {} {}", 42, "abc", 255u, true, 'z') == StringView("42   abc 0xff true z"));
    check(String::format("{:.3f} {:e} {}", 3.14159, 1e10, -0.0) == StringView("3.142 1.000000e+10 -0"));

    const String name("kernel");
    const StringView view("view");
    check(String::format("[{}] [{:<6}] [{:^8}]", name, view, name) == StringView("[kernel] [view  ] [ kernel ]"));

    const Error error(ErrorDomain::Parse, 22, String("not a digit"));
    check(String::format("failed: {}", error) == StringView("failed: parse/22: not a digit"));

    // Longer than the inline buffer, so the string grows while fmt writes into it.
    const auto long_text = String::format("{:->100}", '|');
    check(long_text.size() == 100 && long_text.data()[99] == '|' && long_text.data()[0] == '-');

    // Past fmt's 500-byte inline buffer, so fmt allocates on its own (through auxid_heap_alloc);
    // the runner checks every block comes back. fmt 12.2.1 drops a digit from 767 places up,
    // fixed upstream after that release.
    const auto precise = String::format("{:.700f}", 1.0);
    check(precise.size() == 702 && precise.data()[701] == '0');

    Result<i32> failed = fail("bad value {} at {}", 7, StringView("offset"));
    check(failed.is_err() && failed.unwrap_err().describe() == StringView("bad value 7 at offset"));
  }

#endif

  auto growable_vectors() -> void
  {
    Vec<String> names;
    static_assert(std::is_same_v<Vec<String>::size_type, usize>);
    for (u32 i = 0; i < 100; ++i)
    {
      String name("name-");
      const char digit = static_cast<char>('0' + i % 10);
      name.append(StringView(&digit, 1));
      names.push_back(static_cast<String &&>(name));
    }
    names.emplace_back("last");
    check(names.size() == 101);
    check(names[42] == StringView("name-2"));
    check(names.back() == StringView("last"));

    usize total = 0;
    for (const auto &name : names)
      total += name.size();
    check(total > 0);

    names.pop_back();
    names.resize(10);
    check(names.size() == 10 && !names.empty());
    names.clear();
    check(names.empty());
  }

  auto hash_tables() -> void
  {
    HashMap<u32, String> names;
    for (u32 i = 0; i < 300; ++i)
      check(names.insert_if_absent(i, String("value")));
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
    check(*slots.find(b) == 20);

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
    node.get_mut().value = 3;
    auto other = node;
    check(other->value == 3);

    alignas(16) static u8 buffer[4096];
    memory::ArenaAllocator arena;
    arena.init(buffer);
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

  class SpinLock final : public kernel::ExclusiveLock
  {
public:
    constexpr SpinLock()
    {
    }

    auto acquire() const -> void
    {
      while (m_taken.exchange(true))
      {
      }
    }

    auto release() const -> void
    {
      m_taken.store(false);
    }

private:
    Atomic<bool> m_taken{false};
  };

  constinit const kernel::Locked<u32, SpinLock> g_ticks(1);
  constinit const Atomic<u32> g_started(0);

  struct Header
  {
    u16 kind;
    u16 size;
  };

  AU_LAYOUT(Header, 4, (kind, 0), (size, 2));

  auto kernel_types() -> void
  {
    *g_ticks.lock() += 1;
    check(*g_ticks.lock() == 2);
    check(g_started.fetch_add(1) == 0 && g_started.load() == 1);

    const Cell<u32> cell(3);
    cell.set(4);
    check(cell.get() == 4);

    const u8 raw[] = {0x02, 0x00, 0x12, 0x34, 0x05};
    bytes::Reader reader(raw);
    const auto kind = reader.read_le<u16>();
    const auto size = reader.read_be<u16>();
    check(kind && size);
    const Header header{*kind, *size};
    check(header.kind == 2 && header.size == 0x1234 && !reader.read_le<u16>() && reader.remaining() == 1);

    // SAFETY: the variable stands for a register of a device.
    alignas(4) u32 value = 1;
    AU_UNSAFE const kernel::DeviceMemory device(reinterpret_cast<usize>(&value), sizeof(value));
    const auto control = device.find_register<u32>(0);
    check(control && control->read() == 1 && !device.find_register<u32>(4));

    const auto box = try_make_box<u32>(5u);
    check(box != nullptr && *box == 5);
  }
} // namespace

extern "C" auto auxid_core_smoke() -> u32
{
  results_and_errors();
  strings();
  text_parsing();
  vectors();
#if AUXID_HAS_FP_REGISTERS
  formatting();
#endif
  growable_vectors();
  hash_tables();
  slot_maps_and_queues();
  memory_types();
  kernel_types();
  return g_failures;
}
