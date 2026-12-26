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
#include <auxid_win32.hpp>

// Textual <filesystem>: Path codegen in a module impl unit (Homebrew LLVM
// 22.1.8 hazard, see auxid-env.cpp).
#include <filesystem>
#include <string_view>
#include <utility>

#if !AU_PLATFORM_WINDOWS && !defined(AU_PLATFORM_WASM)
#  include <dlfcn.h>
#endif

module auxid.dl;

import auxid.memory;
import auxid.containers;

namespace au::dl
{
#if defined(AU_PLATFORM_WASM)

  AUXID_API auto Library::open(const filesystem::Path &) -> Result<Library>
  {
    // Honest absence: emscripten dlopen exists only under MAIN_MODULE
    // builds, which Auxid does not target in v1.
    return fail("dl::Library::open: not expressible in a wasm sandbox");
  }

  AUXID_API auto Library::symbol(StringView) -> Result<void *>
  {
    return fail("dl::Library::symbol: not expressible in a wasm sandbox");
  }

  AUXID_API auto Library::close() -> Result<void>
  {
    m_native = nullptr;
    return {};
  }

#elif AU_PLATFORM_WINDOWS

  AUXID_API auto Library::open(const filesystem::Path &path) -> Result<Library>
  {
    // SAFETY: c_str() is null-terminated and outlives the call.
    AU_UNSAFE void *module_handle = ::LoadLibraryW(path.c_str());
    if (module_handle == nullptr)
      return fail(Error::os_last().ctx("dl::Library::open"));
    Library lib;
    lib.m_native = module_handle;
    return lib;
  }

  AUXID_API auto Library::symbol(StringView name) -> Result<void *>
  {
    if (m_native == nullptr)
      return fail("dl::Library::symbol: library is not open");
    const String zname(name);
    // SAFETY: m_native is a live module handle, zname is null-terminated and outlives the call.
    AU_UNSAFE void *address = ::GetProcAddress(m_native, zname.c_str());
    if (address == nullptr)
      return fail(Error::os_last().ctx("dl::Library::symbol"));
    // SAFETY: the address is in the library. The result has nothing of zname.
    AU_UNSAFE return address;
  }

  AUXID_API auto Library::close() -> Result<void>
  {
    if (m_native == nullptr)
      return {};
    void *module_handle = m_native;
    m_native = nullptr;
    // SAFETY: the handle came from LoadLibraryW, and m_native no longer holds it, so it is freed once.
    AU_UNSAFE const int freed = ::FreeLibrary(module_handle);
    if (freed == 0)
      return fail(Error::os_last().ctx("dl::Library::close"));
    return {};
  }

#else // POSIX

  AUXID_API auto Library::open(const filesystem::Path &path) -> Result<Library>
  {
    // SAFETY: c_str() is null-terminated and outlives the call.
    AU_UNSAFE void *handle = ::dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (handle == nullptr)
    {
      // SAFETY: null or a string that is valid until this thread's next dl call.
      AU_UNSAFE const char *reason = ::dlerror();
      // SAFETY: dlerror returned null-terminated text, which is copied here.
      AU_UNSAFE return fail("dl::Library::open: {}", reason != nullptr ? reason : "unknown dlopen failure");
    }
    Library lib;
    lib.m_native = handle;
    return lib;
  }

  AUXID_API auto Library::symbol(StringView name) -> Result<void *>
  {
    if (m_native == nullptr)
      return fail("dl::Library::symbol: library is not open");
    const String zname(name);
    // SAFETY: the result is not used.
    AU_UNSAFE ::dlerror(); // clear any stale error: null symbol values are legal
    // SAFETY: m_native is a live dlopen handle, zname is null-terminated and outlives the call.
    AU_UNSAFE void *address = ::dlsym(m_native, zname.c_str());
    // SAFETY: null or a string that is valid until this thread's next dl call.
    AU_UNSAFE const char *reason = ::dlerror();
    if (reason != nullptr)
      // SAFETY: dlerror returned null-terminated text, which is copied here.
      AU_UNSAFE return fail("dl::Library::symbol: {}", reason);
    // SAFETY: points into the library, not into zname.
    AU_UNSAFE return address;
  }

  AUXID_API auto Library::close() -> Result<void>
  {
    if (m_native == nullptr)
      return {};
    void *handle = m_native;
    m_native = nullptr;
    // SAFETY: the handle came from dlopen, and m_native no longer holds it, so it is closed once.
    AU_UNSAFE const int status = ::dlclose(handle);
    if (status != 0)
    {
      // SAFETY: null or a string that is valid until this thread's next dl call.
      AU_UNSAFE const char *reason = ::dlerror();
      // SAFETY: dlerror returned null-terminated text, which is copied here.
      AU_UNSAFE return fail("dl::Library::close: {}", reason != nullptr ? reason : "unknown dlclose failure");
    }
    return {};
  }

#endif
} // namespace au::dl
