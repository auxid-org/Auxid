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

/* Uses the library like a program of another compiler would. It is plain C99, and CI also builds it with cl. */

#include <words.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_failures = 0;

#define CHECK(condition)                                                                                               \
  do                                                                                                                   \
  {                                                                                                                    \
    if (!(condition))                                                                                                  \
    {                                                                                                                  \
      printf("FAILED %s:%d: %s\n", __FILE__, __LINE__, #condition);                                                    \
      ++g_failures;                                                                                                    \
    }                                                                                                                  \
  } while (0)

static void hook(const char *message, const char *file, uint32_t line)
{
  /* The panic would end the program next. Leaving from here shows that the hook ran first. */
  exit(strcmp(message, "a test of the hook") == 0 && file != NULL && line != 0 ? 0 : 1);
}

int main(int argc, char **argv)
{
  Words *words = NULL;
  WordsInfo info;
  WordsOptions options;
  int i;

  if (argc > 1 && strcmp(argv[1], "panic") == 0)
  {
    words_set_panic_hook(hook);
    words_panic();
  }

  CHECK(words_is_compatible(WORDS_HEADER_VERSION));
  CHECK(!words_is_compatible((uint32_t) 2 << 22));

  /* Without options, and with a struct of the right size. */
  CHECK(words_create(NULL, NULL) != 0);
  CHECK(words_create(NULL, &words) == 0 && words != NULL);
  for (i = 0; i < 1000; ++i)
  {
    char word[16];
    sprintf(word, "w%d", i);
    CHECK(words_add(words, word) == 0);
  }
  CHECK(words_add(words, "much too long") != 0);
  memset(&info, 0, sizeof(info));
  CHECK(words_get_info(words, &info) != 0); /* struct_size is not set */
  info.struct_size = sizeof(info);
  CHECK(words_get_info(words, &info) == 0);
  CHECK(info.struct_size == sizeof(info) && info.count == 1000 && info.max_length == 8 && info.added_later == 5);
  CHECK(info.last.size == 4 && memcmp(info.last.data, "w999", 4) == 0);
  CHECK(info.points.count == 1000 && info.points.data[999].x == 1000.0f && info.points.data[999].y == -1000.0f);

  /* A caller with an older, shorter struct: nothing behind it is touched. */
  memset(&info, 0x55, sizeof(info));
  info.struct_size = 3 * sizeof(uint32_t);
  CHECK(words_get_info(words, &info) == 0);
  CHECK(info.struct_size == 3 * sizeof(uint32_t) && info.count == 1000 && info.max_length == 8);
  CHECK(info.added_later == 0x55555555u);
  words_destroy(words);
  words_destroy(NULL);

  /* Older options: what is behind them is not read. */
  options.struct_size = 2 * sizeof(uint32_t);
  options.max_length = 20;
  options.added_later = 77;
  CHECK(words_create(&options, &words) == 0);
  info.struct_size = sizeof(info);
  CHECK(words_get_info(words, &info) == 0 && info.max_length == 20 && info.added_later == 5);
  words_destroy(words);

  /* A caller with a newer, longer struct. */
  {
    struct
    {
      WordsOptions known;
      uint32_t unknown;
    } longer;

    longer.known.struct_size = sizeof(longer);
    longer.known.max_length = 3;
    longer.known.added_later = 4;
    longer.unknown = 9;
    CHECK(words_create(&longer.known, &words) == 0);
    CHECK(words_get_info(words, &info) == 0 && info.max_length == 3 && info.added_later == 4);
    words_destroy(words);
  }

  options.struct_size = 0;
  CHECK(words_create(&options, &words) != 0 && words == NULL);

  /* Memory of the library and of the program stay apart. */
  {
    void *block = malloc(100);
    free(block);
  }

  if (g_failures == 0)
    printf("ok\n");
  return g_failures == 0 ? 0 : 1;
}
