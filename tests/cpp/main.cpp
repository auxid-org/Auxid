// Auxid: The Rigid C++ Platform.
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// SPDX-License-Identifier: Apache-2.0 OR MIT
// This source code is licensed under the Apache License, Version 2.0, or the MIT License, at your option.
// Copies of both licenses are in the LICENSE-APACHE and LICENSE-MIT files at the root of this project.

#include <auxid/macros.hpp>

import auxid;
import auxid.test;

using namespace au;

auto main(int argc, char *argv[]) -> int
{
  AU_UNUSED(argc);
  AU_UNUSED(argv);

  struct ThreadInitGuard
  {
    ThreadInitGuard()
    {
      auxid::initialize_main_thread();
    }

    ~ThreadInitGuard()
    {
      auxid::terminate_main_thread();
    }
  } _thread_init_guard;

  au::detail::write_stdout("\033[32m\n================================\n"
                           "   LibAuxid - Unit Test Suite\n"
                           "================================\033[0m\n\n");

  return test::TestRegistry::run_all();
}
