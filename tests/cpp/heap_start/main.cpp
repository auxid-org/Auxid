// Auxid: The Rigid C++ Platform.
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// SPDX-License-Identifier: Apache-2.0 OR MIT
// This source code is licensed under the Apache License, Version 2.0, or the MIT License, at your option.
// Copies of both licenses are in the LICENSE-APACHE and LICENSE-MIT files at the root of this project.

// Several threads use the heap for the first time at the same moment. A program of its own, because it only works if
// nothing has used the heap before. ThreadSanitizer finds a race here even if nothing goes wrong.
#include <atomic>
#include <cstdio>
#include <thread>
#include <vector>

import auxid;

using namespace au;

namespace
{
  constexpr int K_THREADS = 8;
  std::atomic<int> g_waiting = 0;
  std::atomic<int> g_wrong = 0;

  auto first_use(int number) -> void
  {
    ++g_waiting;
    while (g_waiting < K_THREADS)
      std::this_thread::yield();

    // Small and huge blocks take different ways through the allocator.
    const usize size = number % 2 == 0 ? 100 : 3'000'000;
    auto *block = static_cast<u8 *>(memory::HeapAllocator::alloc(size));
    block[0] = static_cast<u8>(number);
    block[size - 1] = static_cast<u8>(number);
    std::this_thread::yield();
    if (block[0] != number || block[size - 1] != number)
      ++g_wrong;
    memory::HeapAllocator::free(block);
  }
} // namespace

auto main() -> int
{
#if !defined(__EMSCRIPTEN__) || defined(__EMSCRIPTEN_PTHREADS__)
  std::vector<std::thread> threads;
  for (int i = 0; i < K_THREADS; ++i)
    threads.emplace_back(first_use, i);
  for (std::thread &t : threads)
    t.join();
#endif
  if (g_wrong != 0)
    std::printf("%d threads found their block changed\n", g_wrong.load());
  return g_wrong == 0 ? 0 : 1;
}
