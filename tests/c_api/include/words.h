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

/* The C header of a small library, for the tests of auxid.capi and auxid_add_c_library. */

#ifndef WORDS_H
#define WORDS_H

#include <stdint.h>

#if defined(_WIN32) && defined(WORDS_BUILDING_LIBRARY)
#  define WORDS_API __declspec(dllexport)
#elif defined(_WIN32) && defined(WORDS_SHARED_BUILD)
#  define WORDS_API __declspec(dllimport)
#elif defined(WORDS_BUILDING_LIBRARY)
#  define WORDS_API __attribute__((visibility("default")))
#else
#  define WORDS_API
#endif

#ifdef __cplusplus
extern "C" {
#endif

#define WORDS_HEADER_VERSION (((uint32_t)1 << 22) | ((uint32_t)2 << 12) | (uint32_t)3)

typedef struct WordsText { const char *data; uint32_t size; } WordsText;
typedef struct WordsPoint { float x, y; } WordsPoint;
typedef struct WordsPoints { const WordsPoint *data; uint32_t count; } WordsPoints;

typedef struct WordsOptions
{
  uint32_t struct_size;
  uint32_t max_length;    /* 0: the default, 8 */
  uint32_t added_later;   /* 0: the default, 5 */
} WordsOptions;

typedef struct WordsInfo
{
  uint32_t struct_size;
  uint32_t count;
  uint32_t max_length;
  uint32_t added_later;
  WordsText last;
  WordsPoints points;
} WordsInfo;

typedef struct Words Words;

WORDS_API int32_t words_is_compatible(uint32_t header_version);

/* 0 on success. options can be null. */
WORDS_API int32_t words_create(const WordsOptions *options, Words **out);
WORDS_API int32_t words_add(Words *words, const char *word);
WORDS_API int32_t words_get_info(const Words *words, WordsInfo *out);
WORDS_API void words_destroy(Words *words);

WORDS_API void words_set_panic_hook(void (*hook)(const char *message, const char *file, uint32_t line));
/* Ends the program, like a bug in the library would. */
WORDS_API void words_panic(void);

#ifdef __cplusplus
}
#endif

#endif
