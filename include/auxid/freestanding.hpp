// Auxid: The Rigid C++ Platform.
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// SPDX-License-Identifier: Apache-2.0 OR MIT
// This source code is licensed under the Apache License, Version 2.0, or the MIT License, at your option.
// Copies of both licenses are in the LICENSE-APACHE and LICENSE-MIT files at the root of this project.

// The hooks a freestanding environment provides to libauxid-core. libauxid (the hosted
// library) never calls them. docs/FREESTANDING.md is the full contract.
//
// The header is plain C, so a kernel can implement the hooks in C. Every hook has C
// linkage and must not throw.

#pragma once

#include <stddef.h>
#include <stdint.h>

#if defined(__cplusplus)
#  include <auxid/validator.hpp>
#  define AUXID_HOOK_NOEXCEPT noexcept
#  define AUXID_HOOK_NORETURN [[noreturn]]
#  define AUXID_HOOK_STRICT AU_TRUSTED("only reads its two texts, and stops the system")
#  define AUXID_HOOK_TEXT AU_NULL_TERMINATED
extern "C"
{
#else
#  define AUXID_HOOK_NOEXCEPT
#  define AUXID_HOOK_NORETURN _Noreturn
#  define AUXID_HOOK_STRICT
#  define AUXID_HOOK_TEXT
#endif

  // Returns a block of at least `size` bytes aligned to `align` (a power of two), or null.
  // HeapAllocator panics on null; try_alloc passes it on.
  void *auxid_heap_alloc(size_t size, size_t align) AUXID_HOOK_NOEXCEPT;

  // Resizes a block from auxid_heap_alloc or auxid_heap_realloc, keeping the first
  // min(old_size, new_size) bytes. `ptr` may be null, which means allocate. Returns null
  // and leaves the old block untouched on failure.
  void *auxid_heap_realloc(void *ptr, size_t old_size, size_t new_size, size_t align) AUXID_HOOK_NOEXCEPT;

  // Releases a block. `ptr` may be null. `size` and `align` are the values it was
  // allocated with, except that HeapAllocator::free(ptr) passes size 0 and the natural
  // alignment, so the hook must not depend on `size`.
  void auxid_heap_free(void *ptr, size_t size, size_t align) AUXID_HOOK_NOEXCEPT;

  // Called by panic(), failed unwrap() and every other Auxid bug check. `msg` and `file`
  // are null-terminated. Must not return: a kernel stops the system here. Strict code may call it too, with literals.
  AUXID_HOOK_STRICT AUXID_HOOK_NORETURN void auxid_panic(AUXID_HOOK_TEXT const char *msg,
                                                         AUXID_HOOK_TEXT const char *file,
                                                         uint32_t line) AUXID_HOOK_NOEXCEPT;

  // 64 unpredictable bits, used to seed each HashMap and HashSet against hash flooding.
  // Called once per table, so it should be cheap.
  uint64_t auxid_random_seed(void) AUXID_HOOK_NOEXCEPT;

#if defined(__cplusplus)
}
#endif
