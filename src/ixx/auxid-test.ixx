// Auxid: The Rigid C++ Platform.
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// SPDX-License-Identifier: Apache-2.0 OR MIT
// This source code is licensed under the Apache License, Version 2.0, or the MIT License, at your option.
// Copies of both licenses are in the LICENSE-APACHE and LICENSE-MIT files at the root of this project.

module;

// GCC: no _FORTIFY_SOURCE in module interfaces; see auxid-core.ixx.
#if defined(__GNUC__) && !defined(__clang__)
#  undef _FORTIFY_SOURCE
#endif

#include <auxid/macros.hpp>

#include <cmath>
#include <concepts>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <auxid/format.hpp>
#include <new>
#include <string>
#include <string_view>
#include <type_traits>

export module auxid.test;

import auxid.core;
import auxid.containers;

export namespace au::console
{
  inline constexpr std::string_view RESET = "\033[0m";
  inline constexpr std::string_view RED = "\033[31m";
  inline constexpr std::string_view GREEN = "\033[32m";
  inline constexpr std::string_view YELLOW = "\033[33m";
  inline constexpr std::string_view BLUE = "\033[34m";
  inline constexpr std::string_view MAGENTA = "\033[35m";
  inline constexpr std::string_view CYAN = "\033[36m";
} // namespace au::console

export namespace au::test
{
  template<typename T>
  concept HasToStringMethod = requires(const T &t) {
    { t.to_string() } -> std::convertible_to<String>;
  };

  template<typename T> auto to_string(AU_NULL_TERMINATED const T &value) -> String
  {
    using Decayed = std::decay_t<T>;

    if constexpr (std::is_pointer_v<Decayed>)
    {
      if constexpr (std::is_same_v<Decayed, const char *> || std::is_same_v<Decayed, char *>)
      {
        if (value == nullptr)
          return String("\"nullptr\"");
        return String("\"") + String(value) + "\"";
      }
      else
      {
        if (value == nullptr)
          return String("nullptr");
        return String::format("ptr({})", static_cast<const void *>(value));
      }
    }
    else if constexpr (std::is_arithmetic_v<T>)
    {
      if constexpr (std::is_same_v<Decayed, bool>)
        return Decayed{value} ? String("true") : String("false");
      else if constexpr (std::is_integral_v<Decayed>)
      {
        using Wide = std::conditional_t<std::is_signed_v<Decayed>, long long, unsigned long long>;
        return String(std::to_string(static_cast<Wide>(value)).c_str());
      }
      else
        return String(std::to_string(static_cast<long double>(value)).c_str());
    }
    else if constexpr (std::is_convertible_v<T, String>)
    {
      return String("\"") + String(value) + "\"";
    }
    else if constexpr (HasToStringMethod<T>)
    {
      return value.to_string();
    }
    else
    {
      return String("{Object}");
    }
  }

  class TestFunctor
  {
    static constexpr usize kBufSize = sizeof(void *) * 2;
    using InvokeFn = bool (*)(const void *);

    InvokeFn m_invoke = nullptr;
    alignas(void *) std::byte m_buf[kBufSize]{};

public:
    TestFunctor() = default;

    template<class F>
      requires std::invocable<F> && std::same_as<std::invoke_result_t<F>, bool> && std::is_trivially_copyable_v<F> &&
               (sizeof(F) <= kBufSize) && (alignof(F) <= alignof(void *))
    AU_IMPLICIT TestFunctor(F f) noexcept : m_invoke(&invoke_impl<F>)
    {
      // SAFETY: the constraints above guarantee that m_buf is large and aligned enough for F.
      AU_UNSAFE au::construct_at(reinterpret_cast<F *>(&m_buf), std::move(f));
    }

    TestFunctor(const TestFunctor &other) noexcept : m_invoke(other.m_invoke)
    {
      // SAFETY: if m_invoke is set, both buffers hold kBufSize bytes of a trivially copyable functor.
      AU_UNSAFE if (m_invoke != nullptr) std::memcpy(m_buf, other.m_buf, kBufSize);
    }

    TestFunctor(TestFunctor &&other) noexcept : m_invoke(other.m_invoke)
    {
      // SAFETY: if m_invoke is set, both buffers hold kBufSize bytes of a trivially copyable functor.
      AU_UNSAFE if (m_invoke != nullptr) std::memcpy(m_buf, other.m_buf, kBufSize);
      other.m_invoke = nullptr;
    }

    auto operator=(const TestFunctor &other) noexcept -> TestFunctor &
    {
      if (this != &other)
      {
        m_invoke = other.m_invoke;
        // SAFETY: if m_invoke is set, both buffers hold kBufSize bytes of a trivially copyable functor.
        AU_UNSAFE if (m_invoke != nullptr) std::memcpy(m_buf, other.m_buf, kBufSize);
      }
      return *this;
    }

    auto operator=(TestFunctor &&other) noexcept -> TestFunctor &
    {
      if (this != &other)
      {
        m_invoke = other.m_invoke;
        // SAFETY: if m_invoke is set, both buffers hold kBufSize bytes of a trivially copyable functor.
        AU_UNSAFE if (m_invoke != nullptr) std::memcpy(m_buf, other.m_buf, kBufSize);
        other.m_invoke = nullptr;
      }
      return *this;
    }

    [[nodiscard]] auto operator()() const -> bool
    {
      const auto invoke = m_invoke;
      return invoke != nullptr && invoke(&m_buf);
    }

private:
    template<class F> static auto invoke_impl(const void *p) noexcept(noexcept((*static_cast<const F *>(p))())) -> bool
    {
      // SAFETY: p is m_buf, and m_invoke is this function only while m_buf holds an F.
      AU_UNSAFE return (*static_cast<const F *>(p))();
    }
  };

  struct TestUnit
  {
    String name;
    TestFunctor functor;
  };

  class Block
  {
public:
    virtual ~Block() = default;
    [[nodiscard]] virtual auto get_name() const -> const char * = 0;
    virtual auto declare_tests() -> void = 0;

    auto units() -> Vec<TestUnit> &
    {
      return m_units;
    }

    template<typename T1, typename T2>
    auto check_eq(AU_NULL_TERMINATED const T1 &lhs, AU_NULL_TERMINATED const T2 &rhs,
                  AU_NULL_TERMINATED const char *description) -> bool
    {
      if (lhs != rhs)
      {
        print_fail(description, to_string(lhs), to_string(rhs));
        return false;
      }
      return true;
    }

    template<typename T1, typename T2>
    auto check_neq(AU_NULL_TERMINATED const T1 &lhs, AU_NULL_TERMINATED const T2 &rhs,
                   AU_NULL_TERMINATED const char *description) -> bool
    {
      if (lhs == rhs)
      {
        print_fail(description, to_string(lhs), "NOT " + to_string(rhs));
        return false;
      }
      return true;
    }

    template<typename T>
    auto check_approx(const T lhs, const T rhs, AU_NULL_TERMINATED const char *description,
                      const T epsilon = static_cast<T>(0.001)) -> bool
    {
      static_assert(std::is_floating_point_v<T>, "check_approx only works for floats/doubles");

      if (lhs == static_cast<T>(0.0) || rhs == static_cast<T>(0.0))
      {
        if (std::abs(lhs - rhs) > epsilon)
        {
          print_fail(description, to_string(lhs), to_string(rhs));
          return false;
        }
        return true;
      }

      const T diff = std::abs(lhs - rhs);
      const T larger = std::max(std::abs(lhs), std::abs(rhs));

      if (diff > (larger * epsilon))
      {
        print_fail(description, to_string(lhs), to_string(rhs));
        return false;
      }
      return true;
    }

    auto check(const bool value, AU_NULL_TERMINATED const char *description) -> bool
    {
      if (!value)
      {
        // SAFETY: description is null-terminated, and fmt checked the arguments when this compiled.
        AU_UNSAFE detail::write_stdout(fmt::format("{}    {}... {}FAILED{}\n", console::BLUE,
                                                   std::string_view(description), console::RED, console::RESET));
        return false;
      }
      return true;
    }

    auto check_not(const bool value, AU_NULL_TERMINATED const char *description) -> bool
    {
      if (value)
      {
        // SAFETY: description is null-terminated, and fmt checked the arguments when this compiled.
        AU_UNSAFE detail::write_stdout(fmt::format("{}    {}... {}FAILED{}\n", console::BLUE,
                                                   std::string_view(description), console::RED, console::RESET));
        return false;
      }
      return true;
    }

    auto add_test(AU_NULL_TERMINATED const char *name, TestFunctor functor) -> void
    {
      m_units.push_back({String(name), std::move(functor)});
    }

private:
    auto print_fail(AU_NULL_TERMINATED const char *desc, const String &v1, const String &v2) -> void
    {
      // SAFETY: desc is null-terminated, and fmt checked the arguments when this compiled.
      AU_UNSAFE detail::write_stdout(fmt::format("{}    {}... {}FAILED\n      Expected: {}\n      Actual:   {}{}\n",
                                                 console::BLUE, std::string_view(desc), console::RED,
                                                 std::string_view(v2.data(), v2.size()),
                                                 std::string_view(v1.data(), v1.size()), console::RESET));
    }

    Vec<TestUnit> m_units;
  };

  template<typename T>
  concept ValidBlockClass = std::derived_from<T, Block>;

  namespace impl
  {
    AUXID_API auto print_block_header(std::string_view name) -> void;
    AUXID_API auto print_test_progress(std::string_view name) -> void;
    AUXID_API auto print_test_failed(std::string_view block, std::string_view name) -> void;
    // Whether to run this test. The environment variable AUXID_TEST can name parts of `block::name`, with commas
    // between them. Without it, every test runs.
    AUXID_API auto is_wanted(std::string_view block, std::string_view name) -> bool;
    AUXID_API auto print_blank_line() -> void;
    AUXID_API auto print_discovered(usize count) -> void;
    AUXID_API auto print_summary(usize fail_count, usize test_count, usize block_count) -> void;
  } // namespace impl

  template<bool StopOnFail = false, bool IsVerbose = false> class Runner
  {
public:
    Runner() = default;

    ~Runner()
    {
      summarize();
    }

    template<typename BlockClass>
      requires ValidBlockClass<BlockClass>
    auto test_block() -> void;

    [[nodiscard]] auto fail_count() const noexcept -> usize
    {
      return m_fail_count;
    }

    [[nodiscard]] auto test_count() const noexcept -> usize
    {
      return m_test_count;
    }

private:
    auto summarize() -> void;

    usize m_test_count{0};
    usize m_fail_count{0};
    usize m_block_count{0};
  };

  template<bool StopOnFail, bool IsVerbose>
  template<typename BlockClass>
    requires ValidBlockClass<BlockClass>
  auto Runner<StopOnFail, IsVerbose>::test_block() -> void
  {
    BlockClass b;
    b.declare_tests();
    // SAFETY: the name is a literal in the test's block.
    AU_UNSAFE const String block(b.get_name());

    bool started = false;
    Vec<TestUnit> &units = b.units();
    for (usize i = 0; i < units.size(); ++i)
    {
      TestUnit &v = units[i];
      // SAFETY: the chars and the length of one string.
      AU_UNSAFE const bool wanted =
          impl::is_wanted(std::string_view(block.data(), block.size()), std::string_view(v.name.data(), v.name.size()));
      if (!wanted)
        continue;
      if (!started)
      {
        started = true;
        m_block_count++;
        // SAFETY: the chars and the length of one string.
        AU_UNSAFE impl::print_block_header(std::string_view(block.data(), block.size()));
      }
      m_test_count++;
      if constexpr (IsVerbose)
      {
        // SAFETY: the chars and the length of one string.
        AU_UNSAFE impl::print_test_progress(std::string_view(v.name.data(), v.name.size()));
      }

      const bool result = v.functor();

      if (!result)
      {
        m_fail_count++;
        // SAFETY: the chars and the length of one string.
        AU_UNSAFE impl::print_test_failed(std::string_view(block.data(), block.size()),
                                          std::string_view(v.name.data(), v.name.size()));
        if constexpr (StopOnFail)
        {
          summarize();
          std::exit(-1);
        }
      }
    }
    if (started)
      impl::print_blank_line();
  }

  template<bool StopOnFail, bool IsVerbose> auto Runner<StopOnFail, IsVerbose>::summarize() -> void
  {
    impl::print_summary(m_fail_count, m_test_count, m_block_count);
  }

  using DefaultRunner = Runner<false, true>;

  class AUXID_API TestRegistry
  {
public:
    using TestEntry = void (*)(DefaultRunner &);

    static auto get_entries() -> Vec<TestEntry> &AU_IN(static);
    static auto run_all() -> i32;
  };

  AUXID_API auto register_test_block(TestRegistry::TestEntry entry) -> void;

  template<typename BlockType> auto invoke_test_block(DefaultRunner &r) -> void
  {
    r.test_block<BlockType>();
  }

  template<typename BlockType> struct AutoRegister
  {
    AutoRegister()
    {
      register_test_block(&invoke_test_block<BlockType>);
    }
  };
} // namespace au::test
