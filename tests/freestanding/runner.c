/*
 * Auxid: The Rigid C++ Platform.
 *
 * Copyright (C) 2026 I-A-S (ias@iasoft.dev)
 * Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
 *
 * SPDX-License-Identifier: Apache-2.0 OR MIT
 * This source code is licensed under the Apache License, Version 2.0, or the MIT License, at your option.
 * Copies of both licenses are in the LICENSE-APACHE and LICENSE-MIT files at the root of this project.
 */

/*
 * The environment side of the freestanding smoke test: the hooks libauxid-core calls,
 * implemented on the host C library the way a kernel would implement them on its own
 * allocator, and a main that runs smoke.cpp and checks the heap is balanced.
 */

#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
// posix_memalign is POSIX, not C11: glibc hides it under -std=c11 without this.
#  define _POSIX_C_SOURCE 200112L
#endif

#include <auxid/freestanding.hpp>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#  include <malloc.h>
#endif

extern uint32_t auxid_core_smoke(void);

static long g_live_blocks = 0;
static long g_seed_calls = 0;

static void *aligned_block(size_t size, size_t align)
{
#if defined(_WIN32)
  return _aligned_malloc(size ? size : 1, align);
#else
  void *p = NULL;
  if (posix_memalign(&p, align < sizeof(void *) ? sizeof(void *) : align, size ? size : 1) != 0)
    return NULL;
  return p;
#endif
}

static void release_block(void *ptr)
{
#if defined(_WIN32)
  _aligned_free(ptr);
#else
  free(ptr);
#endif
}

void *auxid_heap_alloc(size_t size, size_t align)
{
  void *p = aligned_block(size, align);
  if (p)
    ++g_live_blocks;
  return p;
}

void *auxid_heap_realloc(void *ptr, size_t old_size, size_t new_size, size_t align)
{
  void *fresh = aligned_block(new_size, align);
  if (!fresh)
    return NULL;
  if (ptr)
  {
    memcpy(fresh, ptr, old_size < new_size ? old_size : new_size);
    release_block(ptr);
  }
  else
  {
    ++g_live_blocks;
  }
  return fresh;
}

void auxid_heap_free(void *ptr, size_t size, size_t align)
{
  (void) size;
  (void) align;
  if (ptr)
  {
    --g_live_blocks;
    release_block(ptr);
  }
}

void auxid_panic(const char *msg, const char *file, uint32_t line)
{
  fprintf(stderr, "[PANIC]: (%s:%lu): %s\n", file, (unsigned long) line, msg);
  abort();
}

uint64_t auxid_random_seed(void)
{
  ++g_seed_calls;
  return 0x9E3779B97F4A7C15ULL * (uint64_t) g_seed_calls;
}

int main(void)
{
  const uint32_t failures = auxid_core_smoke();
  int status = 0;

  if (failures != 0)
  {
    fprintf(stderr, "freestanding smoke: %lu check(s) failed\n", (unsigned long) failures);
    status = 1;
  }
  if (g_live_blocks != 0)
  {
    fprintf(stderr, "freestanding smoke: %ld heap block(s) leaked\n", g_live_blocks);
    status = 1;
  }
  if (g_seed_calls == 0)
  {
    fprintf(stderr, "freestanding smoke: auxid_random_seed was never called\n");
    status = 1;
  }
  if (status == 0)
    printf("freestanding smoke: passed\n");
  return status;
}
