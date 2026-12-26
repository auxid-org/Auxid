// Auxid: The Rigid C++ Platform.
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// SPDX-License-Identifier: Apache-2.0 OR MIT
// This source code is licensed under the Apache License, Version 2.0, or the MIT License, at your option.
// Copies of both licenses are in the LICENSE-APACHE and LICENSE-MIT files at the root of this project.

#include <phrases/phrases.hpp>

// Not from the exit code of a sanitizer, or of a program that could not start.
int main()
{
  return phrases::longest_word("a phrase with several words") == "several" && phrases::longest_word("").empty() ? 0 : 1;
}
