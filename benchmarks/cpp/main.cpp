// Auxid: The Rigid C++ Platform.
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// SPDX-License-Identifier: Apache-2.0 OR MIT
// This source code is licensed under the Apache License, Version 2.0, or the MIT License, at your option.
// Copies of both licenses are in the LICENSE-APACHE and LICENSE-MIT files at the root of this project.

#include <benchmark/benchmark.h>

import auxid;

auto main(int argc, char *argv[]) -> int
{
  au::auxid::MainThreadGuard _main_thread_guard;

  ::benchmark::Initialize(&argc, argv);
#ifdef AUXID_BENCH_COMMIT
  ::benchmark::AddCustomContext("auxid_commit", AUXID_BENCH_COMMIT);
#endif
  if (::benchmark::ReportUnrecognizedArguments(argc, argv))
  {
    return 1;
  }
  ::benchmark::RunSpecifiedBenchmarks();
  ::benchmark::Shutdown();
  return 0;
}
