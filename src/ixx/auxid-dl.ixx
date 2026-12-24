// auxid: trust-level 1
// Auxid: The Rigid C++ Platform.
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// SPDX-License-Identifier: Apache-2.0 OR MIT
// This source code is licensed under the Apache License, Version 2.0, or the MIT License, at your option.
// Copies of both licenses are in the LICENSE-APACHE and LICENSE-MIT files at the root of this project.

// OS Foundation Layer: dynamic libraries (docs/OS-CONTRACT.md). Explicit
// close() reports unload errors; the destructor swallows them (D-010).
// WASM: honest absence.

module;

// GCC: no _FORTIFY_SOURCE in module interfaces; see auxid-core.ixx.
#if defined(__GNUC__) && !defined(__clang__)
#  undef _FORTIFY_SOURCE
#endif

#include <auxid/macros.hpp>

#include <type_traits>
#include <utility>

export module auxid.dl;

export import auxid.core;
export import auxid.fs;
import auxid.containers;

export namespace au::dl
{
  class AUXID_API AU_SEND("the handle works on any thread") Library
  {
public:
    Library() noexcept = default;
    Library(const Library &) = delete;
    auto operator=(const Library &) -> Library & = delete;

    Library(Library &&other) noexcept : m_native(other.m_native)
    {
      other.m_native = nullptr;
    }

    auto operator=(Library &&other) noexcept -> Library &
    {
      if (this != &other)
      {
        (void) close();
        m_native = other.m_native;
        other.m_native = nullptr;
      }
      return *this;
    }

    // Swallows unload errors; use close() to observe them.
    ~Library()
    {
      (void) close();
    }

    [[nodiscard]] static auto open(const filesystem::Path &path) -> Result<Library>;

    // The name must be null-terminated-safe (copied internally).
    [[nodiscard]] auto symbol(StringView name) -> Result<void *>;

    template<typename T>
    AU_NEEDS_TRUSTED("the symbol has type T")
    [[nodiscard]] auto symbol_as(StringView name) -> Result<T>
    {
      static_assert(std::is_pointer_v<T>, "symbol_as<T>: T must be a pointer type");
      auto raw = AU_TRY(symbol(name));
      // SAFETY: the caller vouches that the symbol has type T; the loader has no type to check.
      AU_UNSAFE return reinterpret_cast<T>(raw);
    }

    auto close() -> Result<void>;

    [[nodiscard]] auto is_open() const noexcept -> bool
    {
      return m_native != nullptr;
    }

private:
    // SAFETY: a handle of the system, which only this object has and the destructor closes.
    AU_UNSAFE void *m_native = nullptr;
  };
} // namespace au::dl
