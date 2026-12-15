// auxid: trust-level 1
// Auxid: The Rigid C++ Platform.
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// SPDX-License-Identifier: Apache-2.0 OR MIT
// This source code is licensed under the Apache License, Version 2.0, or the MIT License, at your option.
// Copies of both licenses are in the LICENSE-APACHE and LICENSE-MIT files at the root of this project.

// OS Foundation Layer: time (docs/OS-CONTRACT.md). Deliberately tiny — no
// timers or schedulers; products own their run loops. None of these can fail
// on any supported target, so none return Result.
//
// Declarations-only on purpose: keeping <chrono>/<thread> out of this
// interface's global module fragment avoids MSVC's textual-include-vs-
// imported-module header collisions in consumer TUs.

module;

// GCC: no _FORTIFY_SOURCE in module interfaces; see auxid-core.ixx.
#if defined(__GNUC__) && !defined(__clang__)
#  undef _FORTIFY_SOURCE
#endif

#include <auxid/macros.hpp>

export module auxid.time;

export import auxid.core;

export namespace au::time
{
  // Monotonic nanoseconds since an unspecified epoch. Comparable only within
  // one process lifetime; never goes backwards; unaffected by wall-clock
  // adjustments.
  [[nodiscard]] AUXID_API auto monotonic_ns() -> u64;

  // Milliseconds since the Unix epoch, UTC. Wall time: may jump on clock
  // adjustment — never use for measuring durations.
  [[nodiscard]] AUXID_API auto wall_unix_ms() -> i64;

  // Blocks the calling thread for AT LEAST the requested duration; the OS
  // scheduler may add latency. sleep_ms(0) yields the remainder of the slice.
  AUXID_API auto sleep_ms(u32 milliseconds) -> void;
} // namespace au::time
