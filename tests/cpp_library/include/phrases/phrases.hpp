// Auxid: The Rigid C++ Platform.
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// SPDX-License-Identifier: Apache-2.0 OR MIT
// This source code is licensed under the Apache License, Version 2.0, or the MIT License, at your option.
// Copies of both licenses are in the LICENSE-APACHE and LICENSE-MIT files at the root of this project.

// Plain C++: programs that include this do not need Auxid.
#pragma once

#include <string>
#include <string_view>

namespace phrases
{
  // The first one of them, if several are the longest.
  [[nodiscard]] auto longest_word(std::string_view phrase) -> std::string;
} // namespace phrases
