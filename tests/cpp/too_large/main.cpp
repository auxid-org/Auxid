// Auxid: The Rigid C++ Platform.
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// SPDX-License-Identifier: Apache-2.0 OR MIT
// This source code is licensed under the Apache License, Version 2.0, or the MIT License, at your option.
// Copies of both licenses are in the LICENSE-APACHE and LICENSE-MIT files at the root of this project.

// Asks a container for more elements than there can be bytes. It has to stop the program: a size that wraps around
// gives a small block that says it is a large one (see tests/CMakeLists.txt).
#include <auxid/macros.hpp>

import auxid;

using namespace au;

auto main(int argc, char *argv[]) -> int
{
  const StringView what = argc > 1 ? StringView(argv[1]) : StringView();
  constexpr usize MOST = static_cast<usize>(-1);
  if (what == "vec")
  {
    containers::VecT<u32, usize> numbers;
    numbers.push_back(1);
    numbers.reserve(MOST / 4 + 5); // 16 bytes, if it wraps around.
    numbers.push_back(2);
  }
  else if (what == "vec-resize")
  {
    containers::VecT<u64, usize> numbers;
    numbers.resize(MOST / 8 + 3);
  }
  else if (what == "string")
  {
    String text("a string that is too long to be short");
    text.reserve(MOST);
    text.append("more");
  }
  else if (what == "short-string")
  {
    String text;
    text.reserve(MOST);
    text.append("more");
  }
  else if (what == "map")
  {
    HashMap<u8, u8> map;
    map.reserve(MOST / 8 + 1);
    map.insert_or_assign(1, 2);
  }
  AU_UNUSED(io::print("not stopped\n"));
  return 0;
}
