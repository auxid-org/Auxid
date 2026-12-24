// Auxid: The Rigid C++ Platform.
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// SPDX-License-Identifier: Apache-2.0 OR MIT
// This source code is licensed under the Apache License, Version 2.0, or the MIT License, at your option.
// Copies of both licenses are in the LICENSE-APACHE and LICENSE-MIT files at the root of this project.

#include <utility>

import auxid;
import auxid.test;

using namespace au;

namespace
{
  struct ThreadBlock final : test::Block
  {
    [[nodiscard]] auto get_name() const -> const char * override
    {
      return "core::thread";
    }

    auto declare_tests() -> void override
    {
      add_test("lock_guard_and_try_lock", [this] { return lock_guard_and_try_lock(); });
#if !defined(__EMSCRIPTEN__) || defined(__EMSCRIPTEN_PTHREADS__)
      add_test("thread_execution", [this] { return thread_execution(); });
      add_test("atomic_counts_every_step", [this] { return atomic_counts_every_step(); });
      add_test("mutex_keeps_threads_apart", [this] { return mutex_keeps_threads_apart(); });
      add_test("condition_variable_waits_for_value", [this] { return condition_variable_waits_for_value(); });
#else
      // Single-threaded WASM (AUXID_WASM_THREADS=OFF).
      add_test("thread_create_fails_without_threads", [this] { return thread_create_fails_without_threads(); });
#endif
    }

    auto thread_create_fails_without_threads() -> bool
    {
      bool ran = false;
      auto thread_res = Thread::create([&ran]() { ran = true; });
      return check(thread_res.is_err(), "Thread::create returns Err when built without pthreads") &&
             check(!ran, "entry never runs");
    }

    auto thread_execution() -> bool
    {
      const auto shared = make_arc<Mutex<i32>>(0);

      auto thread_res = Thread::create([shared]() -> void { *shared->lock() = 42; });
      if (!check(thread_res.is_ok(), "Thread::create returns Ok"))
        return false;

      Thread t = std::move(thread_res.unwrap());
      if (!check(t.joinable(), "thread is joinable"))
        return false;

      t.join();
      if (!check_not(t.joinable(), "thread is not joinable after join"))
        return false;

      return check_eq(*shared->lock(), 42, "the thread changed the shared value");
    }

    auto atomic_counts_every_step() -> bool
    {
      const Atomic<i32> number(5);
      if (!check(number.load() == 5 && number.exchange(7) == 5 && number.fetch_sub(1) == 7, "old values come back"))
        return false;
      if (!check(!number.compare_exchange(7, 1) && number.load() == 6 && number.compare_exchange(6, 1), "compare"))
        return false;
      number.store(-2);
      const Atomic<bool> stop;
      if (!check(number.load() == -2 && !stop.load() && !stop.exchange(true) && stop.load(), "store and bool"))
        return false;
#if !defined(__EMSCRIPTEN__) || defined(__EMSCRIPTEN_PTHREADS__)
      const auto next = make_arc<Atomic<usize>>(0);
      const auto sum = make_arc<Atomic<u64>>(0);
      Vec<JThread> threads;
      for (i32 i = 0; i < 4; ++i)
      {
        auto created = JThread::create([next, sum] {
          for (usize at = next->fetch_add(1); at < 1000; at = next->fetch_add(1))
            sum->fetch_add(at);
        });
        if (!check(created.is_ok(), "a thread starts"))
          return false;
        threads.push_back(std::move(created).unwrap());
      }
      for (JThread &thread : threads)
        thread.join();
      return check(next->load() == 1004 && sum->load() == 499500, "each number once");
#else
      return true;
#endif
    }

    auto mutex_keeps_threads_apart() -> bool
    {
      const auto numbers = make_arc<Mutex<Vec<i32>>>();
      {
        const auto work = [numbers]() -> void {
          for (i32 i = 0; i < 1000; ++i)
            numbers->lock()->push_back(i);
        };
        auto a = JThread::create(work);
        auto b = JThread::create(work);
        if (!check(a.is_ok() && b.is_ok(), "threads start"))
          return false;
      }
      return check_eq(numbers->lock()->size(), 2000u, "no element was lost") &&
             check(numbers.is_unique(), "the threads let go of the value");
    }

    auto condition_variable_waits_for_value() -> bool
    {
      struct Shared
      {
        Mutex<i32> value{0};
        ConditionVariable changed{};
      };

      const auto shared = make_arc<Shared>();
      auto thread = JThread::create([shared]() -> void {
        *shared->value.lock() = 7;
        shared->changed.notify_all();
      });
      if (!check(thread.is_ok(), "thread starts"))
        return false;
      auto value = shared->value.lock();
      shared->changed.wait(value, [](const i32 &v) -> bool { return v == 7; });
      return check_eq(*value, 7, "the value is there after waiting");
    }

    auto lock_guard_and_try_lock() -> bool
    {
      RawMutex mutex;
      {
        const LockGuard<RawMutex> lock(mutex);
        if (!check_not(mutex.try_lock(), "a thread cannot lock it twice"))
          return false;
      }
      if (!check(mutex.try_lock(), "free after the guard"))
        return false;
      mutex.unlock();
      return true;
    }
  };

  const test::AutoRegister<ThreadBlock> _registered;
} // namespace
