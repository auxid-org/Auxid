// auxid: trust-level 1
// Auxid: The Rigid C++ Platform.
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// SPDX-License-Identifier: Apache-2.0 OR MIT
// This source code is licensed under the Apache License, Version 2.0, or the MIT License, at your option.
// Copies of both licenses are in the LICENSE-APACHE and LICENSE-MIT files at the root of this project.

// Standard input and output for programs. Text is UTF-8, on a Windows console too.

module;

#include <auxid/macros.hpp>

export module auxid.io;

export import auxid.core;
export import auxid.containers;

export namespace au::io
{
  // More input than this is an error, unless the caller asks for another limit.
  inline constexpr usize K_DEFAULT_LIMIT = usize{1} << 30;

  // Writes the text as it is, without a line break. The system may keep it for a while, so an error can also
  // show up later: a program whose output matters calls flush() at its end.
  AUXID_API auto print(StringView text) -> Result<void>;
  AUXID_API auto print_error(StringView text) -> Result<void>;

  // For programs that read or write bytes and not text. On Windows, the C library changes line breaks in standard input
  // and output, and takes Ctrl+Z (0x1A) for the end of the input. From this call on it does not, also in standard
  // error. It does nothing on other systems. A console stays a console: it has only text. Call it before the first use.
  AUXID_API auto use_bytes() -> Result<void>;

  // Hands everything printed so far to the system.
  AUXID_API auto flush() -> Result<void>;

  // The next line of standard input, without its line break, which is "\n" or "\r\n". A "\r" anywhere else stays, also
  // at the end of the input, as in Rust's lines(). Empty Option: there is no more input. A line with more than `limit`
  // bytes is an error, and the rest of it stays unread.
  AUXID_API auto read_line(usize limit = K_DEFAULT_LIMIT) -> Result<Option<String>>;

  // Everything that is left of standard input.
  AUXID_API auto read_all(usize limit = K_DEFAULT_LIMIT) -> Result<String>;
} // namespace au::io
