// Auxid: The Rigid C++ Platform.
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// SPDX-License-Identifier: Apache-2.0 OR MIT
// This source code is licensed under the Apache License, Version 2.0, or the MIT License, at your option.
// Copies of both licenses are in the LICENSE-APACHE and LICENSE-MIT files at the root of this project.

// Started by CMake with arguments and an input file: compares env::arguments with what main() gets, and reads the input
// (see tests/CMakeLists.txt).
#include <auxid/macros.hpp>

import auxid;

using namespace au;

namespace
{
  // Hands every byte on as it is.
  auto copy_bytes() -> Result<void>
  {
    AU_TRY_DISCARD(io::use_bytes());
    const String all = AU_TRY(io::read_all());
    AU_TRY_DISCARD(io::print(all));
    return io::flush();
  }

  auto run(int argc, char *argv[]) -> Result<void>
  {
    if (argc == 2 && StringView(argv[1]) == "bytes")
      return copy_bytes();

    const Vec<String> arguments = AU_TRY(env::arguments());
    if (arguments.size() != static_cast<usize>(argc))
      return fail(String::format("{} arguments instead of {}", arguments.size(), argc));
    for (usize i = 1; i < arguments.size(); ++i)
    {
      if (arguments[i] != argv[i])
        return fail(String::format("argument {} is [{}] instead of [{}]", i, arguments[i], argv[i]));
    }

    const Option<String> first = AU_TRY(io::read_line());
    if (!first || *first != "first line")
      return fail("the first line is wrong");
    const Option<String> second = AU_TRY(io::read_line());
    if (!second || !second->empty())
      return fail("the second line should be empty");
    if (io::read_line(4).is_ok())
      return fail("a line longer than the limit was read");
    const Option<String> rest = AU_TRY(io::read_line(4));
    if (!rest || *rest != "5678")
      return fail("the rest of the long line is wrong");
    if (AU_TRY(io::read_all()) != "gr\xc3\xbc\xc3\x9f\nno line break")
      return fail("the rest of the input is wrong");
    if (AU_TRY(io::read_line()).has_value() || !AU_TRY(io::read_all()).empty())
      return fail("there is input after its end");

    AU_TRY_DISCARD(io::print("printed\n"));
    return io::flush();
  }
} // namespace

auto main(int argc, char *argv[]) -> int
{
  const Result<void> done = run(argc, argv);
  if (done.is_ok())
    return 0;
  AU_UNUSED(io::print_error(done.unwrap_err().describe()));
  AU_UNUSED(io::print_error("\n"));
  return 1;
}
