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

using namespace au;

namespace phrases
{
  auto split(StringView text) -> Vec<String>
  {
    Vec<String> words;
    String word;
    for (const char c : text)
    {
      if (c != ' ')
        word.push_back(c);
      else if (!word.empty())
        words.push_back(std::exchange(word, String()));
    }
    if (!word.empty())
      words.push_back(std::move(word));
    return words;
  }
} // namespace phrases
