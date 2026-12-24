// Auxid: The Rigid C++ Platform.
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// SPDX-License-Identifier: Apache-2.0 OR MIT
// This source code is licensed under the Apache License, Version 2.0, or the MIT License, at your option.
// Copies of both licenses are in the LICENSE-APACHE and LICENSE-MIT files at the root of this project.

module;

// GCC: no _FORTIFY_SOURCE in module interfaces; see auxid-core.ixx.
#if defined(__GNUC__) && !defined(__clang__)
#  undef _FORTIFY_SOURCE
#endif

#include <auxid/macros.hpp>

export module auxid;

// libauxid-core's `import auxid;` is the three freestanding modules; libauxid adds the rest.
export import auxid.core;
export import auxid.memory;
export import auxid.containers;
#if !AUXID_FREESTANDING
export import auxid.thread;
export import auxid.fs;
export import auxid.time;
export import auxid.env;
export import auxid.io;
export import auxid.ipc;
export import auxid.proc;
export import auxid.dl;
#endif
