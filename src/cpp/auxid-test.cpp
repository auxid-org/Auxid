// Auxid: The Rigid C++ Platform.
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// SPDX-License-Identifier: Apache-2.0 OR MIT
// This source code is licensed under the Apache License, Version 2.0, or the MIT License, at your option.
// Copies of both licenses are in the LICENSE-APACHE and LICENSE-MIT files at the root of this project.

module;

#include <auxid/macros.hpp>

#include <algorithm>
#include <auxid/format.hpp>
#include <cstdlib>
#include <string>
#include <string_view>
#include <vector>

module auxid.test;

namespace au::test
{
  // SAFETY: made on first use and never destroyed before the last test. Tests register before main, on one thread.
  AU_UNSAFE AUXID_API auto TestRegistry::get_entries() -> Vec<TestEntry> &AU_IN(static)
  {
    static Vec<TestEntry> entries;
    return entries;
  }

  AUXID_API auto TestRegistry::run_all() -> i32
  {
    DefaultRunner r;
    Vec<TestEntry> &entries = get_entries();
    impl::print_discovered(entries.size());

    for (usize i = 0; i < entries.size(); ++i)
    {
      const TestEntry entry = entries[i];
      if (entry)
        entry(r);
    }

    return r.fail_count() == 0 ? 0 : 1;
  }

  AUXID_API auto register_test_block(TestRegistry::TestEntry entry) -> void
  {
    TestRegistry::get_entries().push_back(entry);
  }
} // namespace au::test

namespace au::test::impl
{
  AUXID_API auto print_block_header(std::string_view name) -> void
  {
    // SAFETY: fmt checked the arguments against the format string when this compiled, and only reads them.
    AU_UNSAFE detail::write_stdout(fmt::format("{}Testing [{}]...{}\n", console::MAGENTA, name, console::RESET));
  }

  AUXID_API auto print_test_progress(std::string_view name) -> void
  {
    // SAFETY: fmt checked the arguments against the format string when this compiled, and only reads them.
    AU_UNSAFE detail::write_stdout(fmt::format("{}  Testing {}...\n{}", console::YELLOW, name, console::RESET));
  }

  AUXID_API auto print_test_failed(std::string_view block, std::string_view name) -> void
  {
    // SAFETY: fmt checked the arguments against the format string when this compiled, and only reads them.
    AU_UNSAFE detail::write_stdout(fmt::format("{}  FAILED: {}::{}{}\n", console::RED, block, name, console::RESET));
  }

  AUXID_API auto is_wanted(std::string_view block, std::string_view name) -> bool
  {
    // SAFETY: getenv gives null or a null-terminated string, which stays while nobody changes the environment. Tests
    // that do so change it back.
    AU_UNSAFE const char *text = std::getenv("AUXID_TEST");
    if (text == nullptr)
      return true;
    // SAFETY: as above. It is copied, so nothing depends on the environment after this.
    AU_UNSAFE const std::string wanted(text);
    std::string full(block);
    full += "::";
    full += name;
    bool any = false; // Only commas name nothing, and leave nothing out.
    for (std::size_t at = 0; at <= wanted.size();)
    {
      const std::size_t end = std::min(wanted.find(',', at), wanted.size());
      const std::string part = wanted.substr(at, end - at);
      if (!part.empty())
      {
        any = true;
        if (full.find(part) != std::string::npos)
          return true;
      }
      at = end + 1;
    }
    return !any;
  }

  AUXID_API auto print_blank_line() -> void
  {
    detail::write_stdout("\n");
  }

  AUXID_API auto print_discovered(usize count) -> void
  {
    // SAFETY: fmt checked the arguments against the format string when this compiled, and only reads them.
    AU_UNSAFE detail::write_stdout(
        fmt::format("{}[AUTest] Discovered {} Test Blocks\n\n{}", console::CYAN, count, console::RESET));
  }

  AUXID_API auto print_summary(usize fail_count, usize test_count, usize block_count) -> void
  {
    // SAFETY: fmt checked the arguments against the format string when this compiled, and only reads them.
    AU_UNSAFE detail::write_stdout(
        fmt::format("{}\n-----------------------------------\n\t      SUMMARY\n-----------------------------------\n",
                    console::GREEN));

    if (fail_count == 0)
    {
      detail::write_stdout("\n\tALL TESTS PASSED!\n\n");
    }
    else
    {
      const f64 success_rate =
          test_count == 0 ? 0.0 : (100.0 * static_cast<f64>(test_count - fail_count) / static_cast<f64>(test_count));
      // SAFETY: fmt checked the arguments against the format string when this compiled, and only reads them.
      AU_UNSAFE detail::write_stdout(fmt::format("{}{} OF {} TESTS FAILED\n{}Success Rate: {:.2f}%\n", console::RED,
                                                 fail_count, test_count, console::YELLOW, success_rate));
    }

    // SAFETY: fmt checked the arguments against the format string when this compiled, and only reads them.
    AU_UNSAFE detail::write_stdout(
        fmt::format("{}Ran {} test(s) across {} block(s)\n{}-----------------------------------{}\n", console::MAGENTA,
                    test_count, block_count, console::GREEN, console::RESET));
  }
} // namespace au::test::impl
