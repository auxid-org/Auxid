// auxid: trust-level 1
// Auxid: The Rigid C++ Platform.
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// SPDX-License-Identifier: Apache-2.0 OR MIT
// This source code is licensed under the Apache License, Version 2.0, or the MIT License, at your option.
// Copies of both licenses are in the LICENSE-APACHE and LICENSE-MIT files at the root of this project.

module;

#include <auxid/macros.hpp>

#include <chrono>
#include <thread>

module auxid.time;

namespace au::time
{
  AUXID_API auto monotonic_ns() -> u64
  {
    return static_cast<u64>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch())
            .count());
  }

  AUXID_API auto wall_unix_ms() -> i64
  {
    return static_cast<i64>(
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch())
            .count());
  }

  AUXID_API auto sleep_ms(u32 milliseconds) -> void
  {
    if (milliseconds == 0)
    {
      std::this_thread::yield(); // sleep_for may return at once
      return;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(milliseconds));
  }
} // namespace au::time
