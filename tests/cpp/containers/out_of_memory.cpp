// Auxid: The Rigid C++ Platform.
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// SPDX-License-Identifier: Apache-2.0 OR MIT
// This source code is licensed under the Apache License, Version 2.0, or the MIT License, at your option.
// Copies of both licenses are in the LICENSE-APACHE and LICENSE-MIT files at the root of this project.

// The try_ functions of the containers, with an allocator that runs out of memory after a number of bytes. Every
// container is filled with every limit up to one that is enough, so each single allocation fails once.
#include <auxid/macros.hpp>

import auxid;
import auxid.test;

using namespace au;

namespace
{
  // Counts what is in use. alloc and realloc end the program at the limit, as the ones of the heap do.
  struct Limited final : memory::AllocatorBase
  {
    // SAFETY: passes everything on to the heap, which keeps the promise.
    AU_UNSAFE explicit Limited(usize bytes) : limit(bytes)
    {
    }

    auto try_alloc(usize size, usize align) const -> void *
    {
      if (size > limit - used)
      {
        ++refused;
        return nullptr;
      }
      used += size;
      ++calls;
      return memory::HeapAllocator::alloc(size, align);
    }

    auto alloc(usize size, usize align) const -> void *
    {
      void *p = try_alloc(size, align);
      if (p == nullptr)
        panic("Limited: a function without try_ needed memory");
      return p;
    }

    auto alloc(usize size) const -> void *
    {
      return alloc(size, 8);
    }

    auto realloc(void *ptr, usize old_size, usize new_size, usize align) const -> void *
    {
      void *p = alloc(new_size, align);
      // SAFETY: both blocks have at least the smaller size, and ptr came from this allocator.
      AU_UNSAFE if (ptr != nullptr)
      {
        compiler::memcpy(p, ptr, old_size < new_size ? old_size : new_size);
        free(ptr, old_size, align);
      }
      return p;
    }

    auto free(void *ptr, usize size, usize align) const -> void
    {
      if (ptr == nullptr)
        return;
      used -= size;
      // SAFETY: came from the heap, with this size.
      AU_UNSAFE memory::HeapAllocator::free(ptr, size, align);
    }

    usize limit;
    mutable usize used = 0;
    mutable usize calls = 0;
    mutable usize refused = 0;
  };

  using Handle = memory::AllocatorRef<Limited>;

  // Notices an element that is lost, or destroyed twice.
  struct Counted
  {
    explicit Counted(i32 v) : value(v)
    {
      ++alive;
    }

    Counted(Counted &&other) noexcept : value(other.value)
    {
      ++alive;
    }

    auto operator=(Counted &&other) noexcept -> Counted &
    {
      value = other.value;
      return *this;
    }

    Counted(const Counted &) = delete;
    auto operator=(const Counted &) -> Counted & = delete;

    ~Counted()
    {
      --alive;
    }

    i32 value;
    static inline i32 alive = 0;
  };

  struct OutOfMemoryBlock final : test::Block
  {
    [[nodiscard]] auto get_name() const -> const char * override
    {
      return "containers::out_of_memory";
    }

    auto declare_tests() -> void override
    {
      add_test("vec", [this] { return vec<i32>() && vec<Counted>(); });
      add_test("vec_reserve", [this] { return vec_reserve(); });
      add_test("std_vector", [this] { return std_vector<i32>() && std_vector<Counted>(); });
      add_test("std_vector_reserve", [this] { return std_vector_reserve(); });
      add_test("index_type_is_full", [this] { return index_type_is_full(); });
      add_test("string", [this] { return string(); });
      add_test("string_appends_itself", [this] { return string_appends_itself(); });
      add_test("hash_map", [this] { return hash_map(); });
      add_test("hash_map_reserve", [this] { return hash_map_reserve(); });
      add_test("hash_map_erased", [this] { return hash_map_erased(); });
      add_test("hash_set", [this] { return hash_set(); });
      add_test("slot_map", [this] { return slot_map(); });
      add_test("too_large_for_any_heap", [this] { return too_large_for_any_heap(); });
      add_test("box", [this] { return box(); });
    }

    auto box() -> bool
    {
      const i32 before = Counted::alive;
      {
        Limited heap(sizeof(Counted));
        Counted given(4);
        auto first = memory::try_make_box<Counted>(Handle(heap), std::move(given));
        Counted kept(5);
        const auto second = memory::try_make_box<Counted>(Handle(heap), std::move(kept));
        if (!check(first != nullptr && first->value == 4, "there was memory for the first one"))
          return false;
        if (!check(second == nullptr && kept.value == 5 && heap.refused == 1, "the second one took nothing"))
          return false;
        first.reset();
        if (!check(heap.used == 0, "the first one gave its memory back"))
          return false;
      }
      return check(Counted::alive == before, "every object was destroyed once");
    }

    template<typename E> auto is_memory(const E &result) -> bool
    {
      return check(result.is_err() && result.unwrap_err().domain == ErrorDomain::Memory, "says that memory ran out");
    }

    // Calls fill(limit) with growing limits until everything fits. fill returns false if a check failed.
    template<typename F> auto with_every_limit(usize step, F fill) -> bool
    {
      for (usize limit = 0; limit < 100'000; limit += step)
      {
        const Limited memory(limit);
        bool everything = false;
        if (!fill(memory, everything))
          return false;
        if (!check_eq(memory.used, 0u, "everything was freed"))
          return false;
        if (everything)
          return check(limit > 0, "it did not fit into nothing");
      }
      return check(false, "it fits at last");
    }

    template<typename T> auto vec() -> bool
    {
      const bool ok = with_every_limit(4, [this](const Limited &memory, bool &everything) {
        containers::CompactVecBase<T, u32, Handle> v{Handle(memory)};
        i32 added = 0;
        while (added < 60 && v.try_push_back(T(added)).is_ok())
          ++added;
        everything = added == 60;
        if (!everything && !is_memory(v.try_push_back(T(added))))
          return false;
        bool right = v.size() == static_cast<u32>(added);
        for (u32 i = 0; right && i < v.size(); ++i)
        {
          if constexpr (std::is_same_v<T, Counted>)
            right = v[i].value == static_cast<i32>(i);
          else
            right = v[i] == static_cast<i32>(i);
        }
        return check(right, "the elements are unchanged after the failure");
      });
      return ok && check_eq(Counted::alive, 0, "every element was destroyed once");
    }

    auto vec_reserve() -> bool
    {
      const Limited memory(400);
      containers::CompactVecBase<i32, u32, Handle> v{Handle(memory)};
      if (!check(v.try_reserve(100).is_ok(), "exactly fits") || !is_memory(v.try_reserve(101)))
        return false;
      const usize calls = memory.calls;
      for (i32 i = 0; i < 100; ++i)
        v.push_back(i);
      return check_eq(memory.calls, calls, "no memory was needed after try_reserve") && is_memory(v.try_push_back(1)) &&
             check_eq(v.size(), 100u, "still 100");
    }

    // Vec, with the functions that are not its members.
    template<typename T> auto std_vector() -> bool
    {
      const bool ok = with_every_limit(4, [this](const Limited &memory, bool &everything) {
        Vec<T, Handle> v{Handle(memory)};
        usize added = 0;
        while (added < 60 && try_push_back(v, T(static_cast<i32>(added))).is_ok())
          ++added;
        everything = added == 60;
        if (!everything && !is_memory(try_push_back(v, T(static_cast<i32>(added)))))
          return false;
        bool right = v.size() == added;
        for (usize i = 0; right && i < v.size(); ++i)
        {
          if constexpr (std::is_same_v<T, Counted>)
            right = v[i].value == static_cast<i32>(i);
          else
            right = v[i] == static_cast<i32>(i);
        }
        return check(right, "the elements are unchanged after the failure");
      });
      return ok && check_eq(Counted::alive, 0, "every element was destroyed once");
    }

    auto std_vector_reserve() -> bool
    {
      const Limited memory(400);
      {
        Vec<i32, Handle> v{Handle(memory)};
        if (!check(try_reserve(v, 100).is_ok(), "exactly fits") || !is_memory(try_reserve(v, 101)))
          return false;
        const usize calls = memory.calls;
        for (i32 i = 0; i < 100; ++i)
          v.push_back(i);
        if (!check_eq(memory.calls, calls, "no memory was needed after try_reserve") || !is_memory(try_push_back(v, 1)))
          return false;
        if (!check_eq(v.size(), usize{100}, "still 100"))
          return false;
      }
      return check_eq(memory.used, usize{0}, "everything was freed");
    }

    auto index_type_is_full() -> bool
    {
      TinyVec<u8> v;
      for (u32 i = 0; i < 65'535; ++i)
      {
        if (v.try_push_back(static_cast<u8>(i)).is_err())
          return check(false, "65535 elements fit");
      }
      return is_memory(v.try_push_back(1)) && check_eq(v.size(), 65'535u, "unchanged");
    }

    auto string() -> bool
    {
      return with_every_limit(1, [this](const Limited &memory, bool &everything) {
        containers::BasicString<Handle> s{Handle(memory)};
        usize parts = 0;
        while (parts < 40 && s.try_append("0123456").is_ok() && s.try_push_back('.').is_ok())
          ++parts;
        everything = parts == 40;
        if (!everything && !is_memory(s.try_append("a text that does not fit into the part that is left")))
          return false;
        bool right = s.size() >= parts * 8 && s.c_str()[s.size()] == '\0';
        for (usize i = 0; right && i < s.size(); ++i)
          right = s.c_str()[i] == "0123456."[i % 8];
        return check(right, "the text is unchanged after the failure");
      });
    }

    auto string_appends_itself() -> bool
    {
      String s("0123456789");
      for (i32 i = 0; i < 6; ++i)
      {
        if (s.try_append(s).is_err())
          return check(false, "there is memory");
      }
      bool right = s.size() == 640;
      for (usize i = 0; right && i < s.size(); ++i)
        right = s.c_str()[i] == static_cast<char>('0' + i % 10);
      return check(right, "64 times the text");
    }

    using Map = containers::HashMap<i32, i32, containers::Hash<i32>, containers::EqualTo<i32>, Handle>;

    auto map_is_right(const Map &m, i32 count) -> bool
    {
      bool right = m.size() == static_cast<usize>(count) && !m.contains(count);
      for (i32 i = 0; right && i < count; ++i)
      {
        const i32 *value = m.find(i);
        right = value != nullptr && *value == i * 3;
      }
      return check(right, "the entries are unchanged after the failure");
    }

    auto hash_map() -> bool
    {
      return with_every_limit(16, [this](const Limited &memory, bool &everything) {
        Map m{Handle(memory)};
        i32 added = 0;
        while (added < 120 && m.try_insert_if_absent(added, added * 3).is_ok())
          ++added;
        everything = added == 120;
        if (!everything && !is_memory(m.try_insert_if_absent(added, 0)))
          return false;
        if (added > 0)
        {
          const Result<bool> again = m.try_insert_if_absent(0, 99);
          if (!check(again.is_ok() && !again.unwrap(), "a key that is there needs no memory"))
            return false;
        }
        return map_is_right(m, added);
      });
    }

    auto hash_map_reserve() -> bool
    {
      const Limited memory(100'000);
      for (const i32 count : {1, 8, 14, 15, 28, 100, 500})
      {
        Map m{Handle(memory)};
        if (!check(m.try_reserve(static_cast<usize>(count)).is_ok(), "there is memory"))
          return false;
        const usize calls = memory.calls;
        for (i32 i = 0; i < count; ++i)
          m.insert_or_assign(i, i * 3);
        if (!check_eq(memory.calls, calls, "no memory was needed after try_reserve") || !map_is_right(m, count))
          return false;
      }
      return true;
    }

    // Erased entries keep their slots. try_reserve has to count them.
    auto hash_map_erased() -> bool
    {
      const Limited memory(100'000);
      Map m{Handle(memory)};
      if (!check(m.try_reserve(14).is_ok(), "there is memory"))
        return false;
      for (i32 i = 0; i < 14; ++i)
        m.insert_or_assign(i, i * 3);
      for (i32 round = 0; round < 50; ++round)
      {
        m.erase(13);
        if (!check(m.try_reserve(14).is_ok(), "there is room"))
          return false;
        const usize calls = memory.calls;
        m.insert_or_assign(13, 39);
        if (!check_eq(memory.calls, calls, "an erased entry does not make the table grow"))
          return false;
      }
      if (!map_is_right(m, 14))
        return false;

      // The same with try_insert, when there is no memory to grow at all.
      memory.used = memory.limit;
      for (i32 round = 0; round < 50; ++round)
      {
        m.erase(13);
        if (!check(m.try_insert_if_absent(13, 39).is_ok(), "there is still room for 14"))
          return false;
      }
      return map_is_right(m, 14) && is_memory(m.try_insert_if_absent(14, 0)) && map_is_right(m, 14);
    }

    auto hash_set() -> bool
    {
      return with_every_limit(16, [this](const Limited &memory, bool &everything) {
        containers::HashSet<i32, containers::Hash<i32>, containers::EqualTo<i32>, Handle> set{Handle(memory)};
        i32 added = 0;
        while (added < 40 && set.try_insert(added).is_ok())
          ++added;
        everything = added == 40;
        bool right = set.size() == static_cast<usize>(added);
        for (i32 i = 0; right && i < added; ++i)
          right = set.contains(i);
        return check(right, "the entries are unchanged after the failure");
      });
    }

    auto slot_map() -> bool
    {
      return with_every_limit(4, [this](const Limited &memory, bool &everything) {
        containers::SlotMap<i32, Handle> m{Handle(memory)};
        containers::SlotMap<i32, Handle>::Key keys[30];
        i32 added = 0;
        while (added < 30)
        {
          const auto key = m.try_insert(added);
          if (key.is_err())
          {
            if (!is_memory(key))
              return false;
            break;
          }
          keys[added] = key.unwrap();
          ++added;
        }
        everything = added == 30;
        bool right = m.size() == static_cast<u32>(added);
        for (i32 i = 0; right && i < added; ++i)
        {
          const i32 *value = m.find(keys[i]);
          right = value != nullptr && *value == i;
        }
        if (added > 0)
        {
          m.erase(keys[0]);
          right = right && m.try_insert(7).is_ok();
        }
        return check(right, "the values are unchanged after the failure");
      });
    }

    // Sizes that no computer has, on the real heap. AddressSanitizer ends the program for those, so it only gets the
    // ones that the containers refuse themselves.
    auto too_large_for_any_heap() -> bool
    {
      containers::CompactVecBase<u64, usize> v;
      v.push_back(5);
      String s("some text that is too long for the string itself");
      HashMap<u64, u64> m;
      m.insert_or_assign(1, 2);
      constexpr usize all = static_cast<usize>(-1);
      Vec<u64> standard{5};
      if (!is_memory(try_reserve(standard, all)) || !is_memory(try_reserve(standard, all / 8)) ||
          !check(standard.size() == 1 && standard[0] == 5, "unchanged"))
        return false;
      return is_memory(v.try_reserve(all)) && is_memory(v.try_reserve(all / 8)) && is_memory(s.try_reserve(all)) &&
             is_memory(s.try_reserve(all / 2)) && is_memory(m.try_reserve(all)) && check_eq(v[0], 5u, "unchanged") &&
             check_eq(s.size(), 48u, "unchanged") && check(m.contains(1), "unchanged");
    }
  };

  const test::AutoRegister<OutOfMemoryBlock> _registered;
} // namespace
