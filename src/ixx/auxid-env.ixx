// auxid: trust-level 1
// Auxid: The Rigid C++ Platform.
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// SPDX-License-Identifier: Apache-2.0 OR MIT
// This source code is licensed under the Apache License, Version 2.0, or the MIT License, at your option.
// Copies of both licenses are in the LICENSE-APACHE and LICENSE-MIT files at the root of this project.

// OS Foundation Layer: runtime environment (docs/OS-CONTRACT.md). Strings
// are UTF-8 at this API on every platform; UTF-16 conversion happens inside
// the Windows implementation. Compile-time target facts live in au::build
// (auxid.core) — this module is the RUNTIME environment (D-010 ASK-6).
//
// Thread-safety note (contract): the process environment is global mutable
// state; concurrent set/unset against find from other threads is unsafe on
// POSIX (getenv/setenv contract). Mutate the environment before spawning
// threads, or serialize access at the application level.

module;

// GCC: no _FORTIFY_SOURCE in module interfaces; see auxid-core.ixx.
#if defined(__GNUC__) && !defined(__clang__)
#  undef _FORTIFY_SOURCE
#endif

#include <auxid/macros.hpp>

export module auxid.env;

export import auxid.core;
export import auxid.fs;
import auxid.containers;

export namespace au::env
{
  // Missing variable -> nullopt. Present-but-empty -> Some(""). (POSIX
  // cannot always distinguish these two on every libc; the contract
  // documents the honest answer per platform.)
  AUXID_API auto find(StringView name) -> Option<String>;

  AUXID_API auto get_or(StringView name, StringView fallback) -> String;

  AU_NEEDS_TRUSTED("no other thread reads or changes the environment at the same time, also not in the C library")

  AUXID_API auto set(StringView name, StringView value) -> Result<void>;

  AU_NEEDS_TRUSTED("no other thread reads or changes the environment at the same time, also not in the C library")

  AUXID_API auto unset(StringView name) -> Result<void>;

  // The program's command line, as main() gets it: the first element is the program. Always UTF-8, also on Windows,
  // where main() gets the old code page. Not available in a WebAssembly sandbox.
  AUXID_API auto arguments() -> Result<Vec<String>>;

  // Absolute path of the running executable image.
  AUXID_API auto executable_path() -> Result<filesystem::Path>;

  // Conventional per-user directories. Returns the conventional ABSOLUTE
  // path for this platform and app; does NOT create the directory. The
  // per-OS mapping table lives in docs/OS-CONTRACT.md. app_name must be a
  // filesystem-safe single component (not validated in v1).
  enum class StandardDir : u8
  {
    Config,
    Cache,
    Data,
    Runtime,
    Home,
    Temp,
  };

  AUXID_API auto standard_dir(StandardDir dir, StringView app_name) -> Result<filesystem::Path>;
} // namespace au::env
