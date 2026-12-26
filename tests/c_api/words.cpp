// Auxid: The Rigid C++ Platform.
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// SPDX-License-Identifier: Apache-2.0 OR MIT
// This source code is licensed under the Apache License, Version 2.0, or the MIT License, at your option.
// Copies of both licenses are in the LICENSE-APACHE and LICENSE-MIT files at the root of this project.

#include <words.h>

#include <auxid/macros.hpp>
#include <type_traits>

import auxid;
import auxid.capi;

using namespace au;

namespace
{
  struct Point
  {
    f32 x;
    f32 y;
  };

  struct WordList
  {
    Vec<String> words;
    Vec<Point> points;
    // Has thread-local memory for its seeds, which has to fit when unload.c loads this library.
    HashMap<String, u32> counts;
    u32 max_length{8};
    u32 added_later{5};
  };

  static_assert(capi::make_version(1, 2, 3) == WORDS_HEADER_VERSION);
  static_assert(capi::is_compatible(capi::make_version(1, 2, 9), capi::make_version(1, 2, 0)));
  static_assert(capi::is_compatible(capi::make_version(1, 1, 0), capi::make_version(1, 2, 0)));
  static_assert(!capi::is_compatible(capi::make_version(1, 3, 0), capi::make_version(1, 2, 0)));
  static_assert(!capi::is_compatible(capi::make_version(1, 0, 0), capi::make_version(2, 0, 0)));
  static_assert(!capi::is_compatible(capi::make_version(0, 1, 0), capi::make_version(0, 2, 0)));
} // namespace

struct Words
{
  WordList value;
};

int32_t words_is_compatible(uint32_t header_version)
{
  return capi::is_compatible(header_version, WORDS_HEADER_VERSION) ? 1 : 0;
}

int32_t words_create(const WordsOptions *options, Words **out)
{
  if (out == nullptr)
    return 1;
  *out = nullptr;
  WordsOptions in;
  if (!capi::read_struct(options, in))
    return 1;
  WordList list{};
  if (in.max_length != 0)
    list.max_length = in.max_length;
  if (in.added_later != 0)
    list.added_later = in.added_later;
  *out = capi::make_handle<Words>(std::move(list));
  return 0;
}

int32_t words_add(Words *words, const char *word)
{
  if (words == nullptr || word == nullptr || StringView(word).size() > words->value.max_length)
    return 1;
  words->value.words.push_back(String(word));
  const auto n = static_cast<f32>(words->value.words.size());
  words->value.points.push_back(Point{n, -n});
  ++words->value.counts[String(word)];
  return 0;
}

int32_t words_get_info(const Words *words, WordsInfo *out)
{
  if (words == nullptr)
    return 1;
  const WordList &list = words->value;
  WordsInfo info{};
  info.count = capi::to_count(list.words.size());
  info.max_length = list.max_length;
  info.added_later = list.added_later;
  if (!list.words.empty())
    info.last = capi::to_c_text<WordsText>(list.words.back());
  info.points = capi::to_c_list<WordsPoints>(Span<const Point>(list.points));
  return capi::write_struct(info, out) ? 0 : 1;
}

void words_destroy(Words *words)
{
  capi::destroy_handle(words);
}

void words_set_panic_hook(void (*hook)(const char *message, const char *file, uint32_t line))
{
  set_panic_hook(hook);
}

void words_panic(void)
{
  panic("a test of the hook");
}
