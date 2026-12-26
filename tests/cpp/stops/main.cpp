// Auxid: The Rigid C++ Platform.
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// SPDX-License-Identifier: Apache-2.0 OR MIT
// This source code is licensed under the Apache License, Version 2.0, or the MIT License, at your option.
// Copies of both licenses are in the LICENSE-APACHE and LICENSE-MIT files at the root of this project.

// Programs that give up. They have to end by themselves: a debug build on Windows would like to open a window first and
// wait until somebody closes it, and there is nobody at a build server.
#include <cstdlib>
#include <string_view>

import auxid;

auto main(int argc, char **argv) -> int
{
  const std::string_view what = argc > 1 ? argv[1] : "";
  if (what == "panic")
    au::panic("it gives up");
  if (what == "abort")
  {
    const au::auxid::MainThreadGuard guard;
    std::abort();
  }
  return 0;
}
