// Auxid: The Rigid C++ Platform.
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// SPDX-License-Identifier: Apache-2.0 OR MIT
// This source code is licensed under the Apache License, Version 2.0, or the MIT License, at your option.
// Copies of both licenses are in the LICENSE-APACHE and LICENSE-MIT files at the root of this project.

#include <phrases/phrases.hpp>

#include <auxid/macros.hpp>

import auxid;

using namespace au;

namespace phrases
{
  auto split(StringView text) -> Vec<String>;

  auto longest_word(std::string_view phrase) -> std::string
  {
    std::string longest;
    for (const String &word : split(phrase))
    {
      if (word.size() > longest.size())
        longest = std::string(word.c_str(), word.size());
    }
    return longest;
  }
} // namespace phrases
