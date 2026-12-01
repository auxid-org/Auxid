// Auxid: The Rigid C++ Platform.
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// This source code is licensed under the Apache License, Version 2.0.
// A copy of this license is included in the LICENSE file at the root of this project,
// and is also available at <https://www.apache.org/licenses/LICENSE-2.0>.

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
#if !defined(__EMSCRIPTEN__) || defined(__EMSCRIPTEN_PTHREADS__)
      add_test("thread_execution", [this] { return thread_execution(); });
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
      Mutex mtx;
      i32 shared_counter = 0;

      auto thread_res = Thread::create([&mtx, &shared_counter]() {
        LockGuard<Mutex> lock(mtx);
        shared_counter = 42;
      });
      if (!check(thread_res.is_ok(), "Thread::create returns Ok"))
        return false;

      Thread t = std::move(thread_res.unwrap());
      if (!check(t.joinable(), "thread is joinable"))
        return false;

      t.join();
      if (!check_not(t.joinable(), "thread is not joinable after join"))
        return false;

      LockGuard<Mutex> lock(mtx);
      return check_eq(shared_counter, 42, "shared_counter == 42");
    }
  };

  const test::AutoRegister<ThreadBlock> _registered;
} // namespace
