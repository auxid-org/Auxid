// Auxid: The Rigid C++ Platform.
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// SPDX-License-Identifier: Apache-2.0 OR MIT
// This source code is licensed under the Apache License, Version 2.0, or the MIT License, at your option.
// Copies of both licenses are in the LICENSE-APACHE and LICENSE-MIT files at the root of this project.

// Several threads use the heap for the first time at the same moment. A program of its own, because it only works if
// nothing has used the heap before. It compiles the allocator itself instead of linking libauxid, which uses the
// system's allocator in builds with ThreadSanitizer. And that is where a race is found even if nothing goes wrong.
#include <atomic>
#include <cstddef>
#include <cstdio>
#include <thread>
#include <vector>

#include <rpmalloc/rpmalloc.h>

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
    const std::size_t size = number % 2 == 0 ? 100 : 3'000'000;
    auto *block = static_cast<unsigned char *>(rpmalloc(size));
    if (block == nullptr)
    {
      ++g_wrong;
      return;
    }
    block[0] = static_cast<unsigned char>(number);
    block[size - 1] = static_cast<unsigned char>(number);
    std::this_thread::yield();
    if (block[0] != number || block[size - 1] != number)
      ++g_wrong;
    rpfree(block);
  }
} // namespace

auto main() -> int
{
  std::vector<std::thread> threads;
  for (int i = 0; i < K_THREADS; ++i)
    threads.emplace_back(first_use, i);
  for (std::thread &t : threads)
    t.join();
  if (g_wrong != 0)
    std::printf("%d threads have no block of their own\n", g_wrong.load());
  return g_wrong == 0 ? 0 : 1;
}
