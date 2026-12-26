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

// Freestanding headers only, here and in auxid.memory and auxid.containers: these three
// modules are also libauxid-core (docs/FREESTANDING.md). Hosted headers go in the
// !AUXID_FREESTANDING block.
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <new>
#include <source_location>
#include <string_view>
#include <type_traits>
#include <utility>
#include <version>

#if AUXID_FREESTANDING
#  include <auxid/freestanding.hpp>
#  include <string.h>
#else
#  include <condition_variable>
#  include <cstdlib>
#  include <cstring>
#  include <mutex>
#endif

#if defined(__cpp_lib_expected)
#  include <expected>
#endif

export module auxid.core;

export namespace au
{
  using u8 = std::uint8_t;
  using u16 = std::uint16_t;
  using u32 = std::uint32_t;
  using u64 = std::uint64_t;

  using i8 = std::int8_t;
  using i16 = std::int16_t;
  using i32 = std::int32_t;
  using i64 = std::int64_t;

  using f32 = float;
  using f64 = double;

  using usize = std::size_t;
  using isize = std::ptrdiff_t;
  using alignval = std::align_val_t;

  template<typename T> [[nodiscard]] constexpr auto mut(T &&arg) noexcept -> T &&
  {
    return std::forward<T>(arg);
  }
} // namespace au

export namespace au::compiler
{
  template<class T> constexpr auto addressof(T &arg) noexcept -> T *
  {
    return std::addressof(arg);
  }

  template<class T> auto addressof(const T &&) -> const T * = delete;

  [[noreturn]] inline auto trap() noexcept -> void
  {
#if AUXID_FREESTANDING
    __builtin_trap();
#elif defined(__has_builtin)
#  if __has_builtin(__builtin_trap)
    __builtin_trap();
#  else
    std::abort();
#  endif
#else
    std::abort();
#endif
  }

  // The C string functions Auxid uses. A freestanding environment must provide them (the
  // compiler emits calls to the mem* ones anyway); the builtins let the compiler inline
  // them even under -ffreestanding, which implies -fno-builtin.
  AU_NEEDS_TRUSTED("both have n readable bytes")

  inline auto memcmp(const void *lhs, const void *rhs, std::size_t n) noexcept -> int
  {
#if AUXID_FREESTANDING
    // SAFETY: the caller passes n readable bytes on both sides.
    AU_UNSAFE return __builtin_memcmp(lhs, rhs, n);
#else
    // SAFETY: the caller passes n readable bytes on both sides.
    AU_UNSAFE return std::memcmp(lhs, rhs, n);
#endif
  }

  inline auto strlen(AU_NULL_TERMINATED const char *s) noexcept -> std::size_t
  {
#if AUXID_FREESTANDING
    // SAFETY: the caller passes a null-terminated string.
    AU_UNSAFE return __builtin_strlen(s);
#else
    // SAFETY: the caller passes a null-terminated string.
    AU_UNSAFE return std::strlen(s);
#endif
  }

  AU_NEEDS_TRUSTED("p has n readable bytes")

  inline auto memchr(const void *p, int c, std::size_t n) noexcept -> const void *
  {
#if AUXID_FREESTANDING
    // SAFETY: the caller passes n readable bytes.
    AU_UNSAFE return __builtin_memchr(p, c, n);
#else
    // SAFETY: the caller passes n readable bytes.
    AU_UNSAFE return std::memchr(p, c, n);
#endif
  }

  AU_NEEDS_TRUSTED("both have n bytes, which do not overlap")

  inline auto memcpy(void *AU_IN(d) dst, const void *src, std::size_t n) noexcept -> void *AU_IN(d)
  {
#if AUXID_FREESTANDING
    // SAFETY: the caller passes n bytes on both sides, and they do not overlap.
    AU_UNSAFE return __builtin_memcpy(dst, src, n);
#else
    // SAFETY: the caller passes n bytes on both sides, and they do not overlap.
    AU_UNSAFE return std::memcpy(dst, src, n);
#endif
  }

  AU_NEEDS_TRUSTED("both have n bytes")

  inline auto memmove(void *AU_IN(d) dst, const void *src, std::size_t n) noexcept -> void *AU_IN(d)
  {
#if AUXID_FREESTANDING
    // SAFETY: the caller passes n bytes on both sides.
    AU_UNSAFE return __builtin_memmove(dst, src, n);
#else
    // SAFETY: the caller passes n bytes on both sides.
    AU_UNSAFE return std::memmove(dst, src, n);
#endif
  }

  AU_NEEDS_TRUSTED("dst has n writable bytes")

  inline auto memset(void *dst, int value, std::size_t n) noexcept -> void *
  {
#if AUXID_FREESTANDING
    // SAFETY: the caller passes n writable bytes.
    AU_UNSAFE return __builtin_memset(dst, value, n);
#else
    // SAFETY: the caller passes n writable bytes.
    AU_UNSAFE return std::memset(dst, value, n);
#endif
  }
} // namespace au::compiler

export namespace au
{
  template<class T> constexpr auto addressof(T &arg) noexcept -> T *
  {
    return compiler::addressof(arg);
  }

  template<class T, class... Args>
  AU_NEEDS_TRUSTED("p is storage for a T that holds no live object")
  constexpr auto construct_at(T *AU_IN(p) p, Args &&...args) -> T *AU_IN(p)
  {
    // SAFETY: the caller passes storage for a T that holds no live object, as for std::construct_at.
    AU_UNSAFE return ::new (static_cast<void *>(p)) T(static_cast<Args &&>(args)...);
  }

  template<class T> AU_NEEDS_TRUSTED("p is a live T that nobody uses again") constexpr auto destroy_at(T *p) -> void
  {
    if constexpr (std::is_array_v<T>)
    {
      // SAFETY: the caller passes a live array.
      AU_UNSAFE for (auto &elem : *p) au::destroy_at(compiler::addressof(elem));
    }
    else
    {
      if constexpr (!std::is_trivially_destructible_v<T>)
      {
        // SAFETY: the caller passes a live T and does not use it again.
        AU_UNSAFE p->~T();
      }
    }
  }
} // namespace au

export namespace au
{
  template<typename E> class Unexpected
  {
public:
    constexpr explicit Unexpected(AU_NULL_TERMINATED E &&v) : m_val(std::move(v))
    {
    }

    constexpr explicit Unexpected(AU_NULL_TERMINATED const E &v) : m_val(v)
    {
    }

    // Moves the error out.
    AU_NULL_TERMINATED [[nodiscard]] constexpr auto take() && -> E
    {
      // SAFETY: if this is a pointer to text, the constructors needed it to be null-terminated.
      AU_UNSAFE return std::move(m_val);
    }

private:
    E m_val;
  };

  template<typename E> [[nodiscard]] constexpr auto fail(AU_NULL_TERMINATED E &&error) -> Unexpected<std::decay_t<E>>
  {
    return Unexpected<std::decay_t<E>>(std::forward<E>(error));
  }

  [[noreturn]] extern AUXID_API auto panic_handler(AU_NULL_TERMINATED const char *msg,
                                                   AU_NULL_TERMINATED const char *file, u32 line) -> void;

  [[noreturn]] AUXID_API auto panic_at(AU_NULL_TERMINATED const char *msg, AU_NULL_TERMINATED const char *file,
                                       u32 line) -> void;

  [[noreturn]] AUXID_API auto panic(AU_NULL_TERMINATED const char *msg,
                                    std::source_location loc = std::source_location::current()) -> void;

#if !AUXID_FREESTANDING
  using PanicHook = void (*)(const char *message, const char *file, u32 line);

  // Calls the hook before a panic ends the program, for example to write the message to a log. The program ends in any
  // case. Null removes it. Undefined arithmetic (AUXID_CHECKED_ARITHMETIC) stops without a panic, and without the hook.
  AUXID_API auto set_panic_hook(PanicHook hook) -> void;
#endif
} // namespace au

#if !AUXID_FREESTANDING
export namespace au::detail
{
  // Writes UTF-8 text to the standard streams, where C++23 code would use
  // std::print. A Windows console receives it as UTF-16, so it shows correctly
  // whatever the active code page. Never allocates. False: not everything was written.
  // Programs use au::io::print, which returns an error.
  AUXID_API auto write_stdout(std::string_view text) noexcept -> bool;
  AUXID_API auto write_stderr(std::string_view text) noexcept -> bool;
} // namespace au::detail
#endif

export namespace au
{
  template<typename T, typename E>
  class [[nodiscard]] AU_SEND("owns its value", send) AU_SYNC("const functions only read", sync) ResultT
  {
    union AU_TRUSTED("m_is_ok says which one is alive") {
      T m_val;
      E m_err;
    };

    bool m_is_ok;

public:
    AU_IMPLICIT constexpr ResultT(const T &val)
      requires std::is_copy_constructible_v<T>
        : m_val(val), m_is_ok(true)
    {
    }

    // SAFETY: starts m_val, and m_is_ok says so.
    AU_UNSAFE AU_IMPLICIT constexpr ResultT(T &&val)
      requires std::is_move_constructible_v<T>
        : m_val(std::move(val)), m_is_ok(true)
    {
    }

    template<typename ErrT>
    AU_IMPLICIT constexpr ResultT(Unexpected<ErrT> &&failure) : m_err(std::move(failure).take()), m_is_ok(false)
    {
    }

#if defined(__cpp_lib_expected)
    AU_IMPLICIT constexpr ResultT(const std::expected<T, E> &exp) : m_is_ok(exp.has_value())
    {
      // SAFETY: construction sets m_is_ok and builds the member it names.
      AU_UNSAFE if (m_is_ok) au::construct_at(&m_val, *exp);
      else au::construct_at(&m_err, exp.error());
    }

    AU_IMPLICIT constexpr ResultT(std::expected<T, E> &&exp) : m_is_ok(exp.has_value())
    {
      // SAFETY: construction sets m_is_ok and builds the member it names.
      AU_UNSAFE if (m_is_ok) au::construct_at(&m_val, std::move(*exp));
      else au::construct_at(&m_err, std::move(exp.error()));
    }

    AU_IMPLICIT [[nodiscard]] constexpr operator std::expected<T, E>() const &
    {
      // SAFETY: m_is_ok says which union member is alive.
      AU_UNSAFE if (m_is_ok) return std::expected<T, E>{m_val};
      // SAFETY: m_is_ok says which union member is alive.
      AU_UNSAFE return std::expected<T, E>{std::unexpect, m_err};
    }

    AU_IMPLICIT [[nodiscard]] constexpr operator std::expected<T, E>() &&
    {
      // SAFETY: m_is_ok says which union member is alive.
      AU_UNSAFE if (m_is_ok) return std::expected<T, E>{std::move(m_val)};
      // SAFETY: m_is_ok says which union member is alive.
      AU_UNSAFE return std::expected<T, E>{std::unexpect, std::move(m_err)};
    }
#endif

    constexpr ~ResultT()
    {
      // SAFETY: m_is_ok says which union member is alive.
      AU_UNSAFE if (m_is_ok)
      {
        if constexpr (!std::is_trivially_destructible_v<T>)
          au::destroy_at(&m_val);
      }
      else
      {
        if constexpr (!std::is_trivially_destructible_v<E>)
          au::destroy_at(&m_err);
      }
    }

    constexpr ResultT(const ResultT &other)
      requires(std::is_copy_constructible_v<T> && std::is_copy_constructible_v<E>)
        : m_is_ok(other.m_is_ok)
    {
      // SAFETY: m_is_ok is copied from other, so both name the same member.
      AU_UNSAFE if (m_is_ok) au::construct_at(&m_val, other.m_val);
      else au::construct_at(&m_err, other.m_err);
    }

    constexpr ResultT(ResultT &&other) noexcept
      requires(std::is_move_constructible_v<T> && std::is_move_constructible_v<E>)
        : m_is_ok(other.m_is_ok)
    {
      // SAFETY: m_is_ok is copied from other, so both name the same member.
      AU_UNSAFE if (m_is_ok) au::construct_at(&m_val, std::move(other.m_val));
      else au::construct_at(&m_err, std::move(other.m_err));
    }

    constexpr auto operator=(const ResultT &other) -> ResultT &
      requires(std::is_copy_constructible_v<T> && std::is_copy_constructible_v<E>)
    {
      if (this == &other)
        return *this;

      // SAFETY: each m_is_ok says which member is alive. The last branch ends one and starts the other before
      // m_is_ok changes.
      AU_UNSAFE if (m_is_ok && other.m_is_ok)
      {
        m_val = other.m_val;
      }
      else if (!m_is_ok && !other.m_is_ok)
      {
        m_err = other.m_err;
      }
      else
      {
        if (m_is_ok)
        {
          if constexpr (!std::is_trivially_destructible_v<T>)
            au::destroy_at(&m_val);
          au::construct_at(&m_err, other.m_err);
        }
        else
        {
          if constexpr (!std::is_trivially_destructible_v<E>)
            au::destroy_at(&m_err);
          au::construct_at(&m_val, other.m_val);
        }
        m_is_ok = other.m_is_ok;
      }
      return *this;
    }

    constexpr auto operator=(ResultT &&other) noexcept -> ResultT &
      requires(std::is_move_constructible_v<T> && std::is_move_constructible_v<E>)
    {
      if (this == &other)
        return *this;

      // SAFETY: each m_is_ok says which member is alive. The last branch ends one and starts the other before
      // m_is_ok changes.
      AU_UNSAFE if (m_is_ok && other.m_is_ok)
      {
        m_val = std::move(other.m_val);
      }
      else if (!m_is_ok && !other.m_is_ok)
      {
        m_err = std::move(other.m_err);
      }
      else
      {
        if (m_is_ok)
        {
          if constexpr (!std::is_trivially_destructible_v<T>)
            au::destroy_at(&m_val);
          au::construct_at(&m_err, std::move(other.m_err));
        }
        else
        {
          if constexpr (!std::is_trivially_destructible_v<E>)
            au::destroy_at(&m_err);
          au::construct_at(&m_val, std::move(other.m_val));
        }
        m_is_ok = other.m_is_ok;
      }
      return *this;
    }

    constexpr auto unwrap(std::source_location loc = std::source_location::current()) & -> T &
    {
      if (!m_is_ok)
        au::panic("Called unwrap() on an Error Result", loc);
      // SAFETY: m_is_ok says which union member is alive.
      AU_UNSAFE return m_val;
    }

    constexpr auto unwrap(std::source_location loc = std::source_location::current()) const & -> const T &
    {
      if (!m_is_ok)
        au::panic("Called unwrap() on an Error Result", loc);
      // SAFETY: m_is_ok says which union member is alive.
      AU_UNSAFE return m_val;
    }

    constexpr auto unwrap(std::source_location loc = std::source_location::current()) && -> T
    {
      if (!m_is_ok)
        au::panic("Called unwrap() on an Error Result", loc);
      // SAFETY: m_is_ok says which union member is alive.
      AU_UNSAFE return std::move(m_val);
    }

    constexpr auto unwrap_err(std::source_location loc = std::source_location::current()) const & -> const E &
    {
      if (m_is_ok)
        au::panic("Called unwrap_err() on an Ok Result", loc);
      // SAFETY: m_is_ok says which union member is alive.
      AU_UNSAFE return m_err;
    }

    // Non-const overload so std::move(res.unwrap_err()) is a real move: the
    // const& overload alone yields const E&& — which binds to E's COPY
    // constructor. AU_TRY error propagation relies on this overload.
    constexpr auto unwrap_err(std::source_location loc = std::source_location::current()) & -> E &
    {
      if (m_is_ok)
        au::panic("Called unwrap_err() on an Ok Result", loc);
      // SAFETY: m_is_ok says which union member is alive.
      AU_UNSAFE return m_err;
    }

    constexpr auto err(std::source_location loc = std::source_location::current()) const & -> const E &
    {
      return unwrap_err(loc);
    }

    constexpr auto error(std::source_location loc = std::source_location::current()) const & -> const E &
    {
      return unwrap_err(loc);
    }

    [[nodiscard]] constexpr auto is_ok() const -> bool
    {
      return m_is_ok;
    }

    [[nodiscard]] constexpr auto is_err() const -> bool
    {
      return !m_is_ok;
    }

    [[nodiscard]] constexpr auto has_value() const -> bool
    {
      return m_is_ok;
    }

    constexpr auto operator*() & -> T &
    {
      return unwrap();
    }

    constexpr auto operator*() const & -> const T &
    {
      return unwrap();
    }

    constexpr auto operator->() -> T *
    {
      return &unwrap();
    }

    constexpr auto operator->() const -> const T *
    {
      return &unwrap();
    }

    constexpr explicit operator bool() const
    {
      return is_ok();
    }
  };

  template<typename E>
  class [[nodiscard]] AU_SEND("owns its value", send) AU_SYNC("const functions only read", sync) ResultT<void, E>
  {
    union AU_TRUSTED("m_is_ok says whether it is alive") {
      E m_err;
    };

    bool m_is_ok;

public:
    constexpr ResultT() : m_is_ok(true)
    {
    }

    template<typename ErrT>
    AU_IMPLICIT constexpr ResultT(Unexpected<ErrT> &&failure) : m_err(std::move(failure).take()), m_is_ok(false)
    {
    }

    constexpr ResultT(ResultT &&other) noexcept : m_is_ok(other.m_is_ok)
    {
      // SAFETY: m_is_ok is copied from other, so both name the same member.
      AU_UNSAFE if (!m_is_ok) au::construct_at(&m_err, std::move(other.m_err));
    }

    constexpr ResultT(const ResultT &other)
      requires std::is_copy_constructible_v<E>
        : m_is_ok(other.m_is_ok)
    {
      // SAFETY: m_is_ok is copied from other, so both name the same member.
      AU_UNSAFE if (!m_is_ok) au::construct_at(&m_err, other.m_err);
    }

    constexpr auto operator=(const ResultT &other) -> ResultT &
      requires std::is_copy_constructible_v<E>
    {
      if (this == &other)
        return *this;

      // SAFETY: each m_is_ok says whether m_err is alive; m_is_ok changes after m_err is built or destroyed.
      AU_UNSAFE if (!m_is_ok && !other.m_is_ok)
      {
        m_err = other.m_err;
      }
      else
      {
        if (!m_is_ok)
        {
          if constexpr (!std::is_trivially_destructible_v<E>)
            au::destroy_at(&m_err);
        }
        if (!other.m_is_ok)
          au::construct_at(&m_err, other.m_err);
        m_is_ok = other.m_is_ok;
      }
      return *this;
    }

    constexpr auto operator=(ResultT &&other) noexcept -> ResultT &
      requires std::is_move_constructible_v<E>
    {
      if (this == &other)
        return *this;

      // SAFETY: each m_is_ok says whether m_err is alive; m_is_ok changes after m_err is built or destroyed.
      AU_UNSAFE if (!m_is_ok && !other.m_is_ok)
      {
        m_err = std::move(other.m_err);
      }
      else
      {
        if (!m_is_ok)
        {
          if constexpr (!std::is_trivially_destructible_v<E>)
            au::destroy_at(&m_err);
        }
        if (!other.m_is_ok)
          au::construct_at(&m_err, std::move(other.m_err));
        m_is_ok = other.m_is_ok;
      }
      return *this;
    }

#if defined(__cpp_lib_expected)
    AU_IMPLICIT constexpr ResultT(const std::expected<void, E> &exp) : m_is_ok(exp.has_value())
    {
      // SAFETY: construction sets m_is_ok and builds m_err if it is false.
      AU_UNSAFE if (!m_is_ok) au::construct_at(&m_err, exp.error());
    }

    AU_IMPLICIT constexpr ResultT(std::expected<void, E> &&exp) : m_is_ok(exp.has_value())
    {
      // SAFETY: construction sets m_is_ok and builds m_err if it is false.
      AU_UNSAFE if (!m_is_ok) au::construct_at(&m_err, std::move(exp.error()));
    }

    AU_IMPLICIT [[nodiscard]] constexpr operator std::expected<void, E>() const &
    {
      if (m_is_ok)
        return std::expected<void, E>{};
      // SAFETY: m_is_ok says which union member is alive.
      AU_UNSAFE return std::expected<void, E>{std::unexpect, m_err};
    }

    AU_IMPLICIT [[nodiscard]] constexpr operator std::expected<void, E>() &&
    {
      if (m_is_ok)
        return std::expected<void, E>{};
      // SAFETY: m_is_ok says which union member is alive.
      AU_UNSAFE return std::expected<void, E>{std::unexpect, std::move(m_err)};
    }
#endif

    constexpr ~ResultT()
    {
      // SAFETY: m_is_ok says whether m_err is alive.
      AU_UNSAFE if (!m_is_ok)
      {
        if constexpr (!std::is_trivially_destructible_v<E>)
          au::destroy_at(&m_err);
      }
    }

    constexpr auto unwrap(std::source_location loc = std::source_location::current()) const -> void
    {
      if (!m_is_ok)
        au::panic("Called unwrap() on an Error Result", loc);
    }

    [[nodiscard]] constexpr auto is_ok() const -> bool
    {
      return m_is_ok;
    }

    [[nodiscard]] constexpr auto is_err() const -> bool
    {
      return !m_is_ok;
    }

    [[nodiscard]] constexpr auto has_value() const -> bool
    {
      return m_is_ok;
    }

    constexpr auto unwrap_err(std::source_location loc = std::source_location::current()) const & -> const E &
    {
      if (m_is_ok)
        au::panic("Called unwrap_err() on an Ok Result", loc);
      // SAFETY: m_is_ok says which union member is alive.
      AU_UNSAFE return m_err;
    }

    // See the primary template: required for AU_TRY to move rather than copy.
    constexpr auto unwrap_err(std::source_location loc = std::source_location::current()) & -> E &
    {
      if (m_is_ok)
        au::panic("Called unwrap_err() on an Ok Result", loc);
      // SAFETY: m_is_ok says which union member is alive.
      AU_UNSAFE return m_err;
    }

    constexpr auto err(std::source_location loc = std::source_location::current()) const & -> const E &
    {
      return unwrap_err(loc);
    }

    constexpr auto error(std::source_location loc = std::source_location::current()) const & -> const E &
    {
      return unwrap_err(loc);
    }

    constexpr explicit operator bool() const
    {
      return is_ok();
    }
  };
} // namespace au

// Compile-time facts about the BUILD TARGET. Runtime environment (variables,
// paths) lives in auxid.env / au::env (D-010 ASK-6 ruling).
export namespace au::build
{
#if defined(NDEBUG)
  inline constexpr bool IS_DEBUG = false;
  inline constexpr bool IS_RELEASE = true;
#else
  inline constexpr bool IS_DEBUG = true;
  inline constexpr bool IS_RELEASE = false;
#endif

#if AU_PLATFORM_WINDOWS
  inline constexpr bool IS_WINDOWS = true;
  inline constexpr bool IS_UNIX = false;
#else
  inline constexpr bool IS_WINDOWS = false;
  inline constexpr bool IS_UNIX = true;
#endif

  // True in libauxid-core, false in libauxid.
  inline constexpr bool IS_FREESTANDING = AUXID_FREESTANDING != 0;

  inline constexpr usize MAX_PATH_LEN = 4096;
} // namespace au::build

export namespace au
{
  struct Version
  {
    u32 major = 0;
    u32 minor = 0;
    u32 patch = 0;

    [[nodiscard]] constexpr auto to_u64() const -> u64
    {
      return (static_cast<u64>(major) << 40) | (static_cast<u64>(minor) << 16) | (static_cast<u64>(patch));
    }
  };
} // namespace au

export namespace au
{
  // A number, bool or enum that threads can change without a lock:
  //   const auto next = make_arc<Atomic<usize>>(0);
  //   const usize mine = next->fetch_add(1);
  // Every function is const, so threads can share one through an Arc. All threads see all changes in one order. For
  // values that belong together, take a Mutex.
  template<typename T>
    requires((std::is_integral_v<T> || std::is_enum_v<T>) && std::is_same_v<T, std::remove_cv_t<T>>)
  class AU_SEND("made to be used by several threads") AU_SYNC("made to be used by several threads") Atomic
  {
public:
    Atomic() = default;

    constexpr explicit Atomic(T value) : m_value(value)
    {
    }

    ~Atomic() = default;
    Atomic(const Atomic &) = delete;
    auto operator=(const Atomic &) -> Atomic & = delete;

    [[nodiscard]] auto load() const -> T
    {
      // SAFETY: safe from any thread.
      AU_UNSAFE return m_value.load();
    }

    auto store(T value) const -> void
    {
      // SAFETY: safe from any thread.
      AU_UNSAFE m_value.store(value);
    }

    // The value before.
    auto exchange(T value) const -> T
    {
      // SAFETY: safe from any thread.
      AU_UNSAFE return m_value.exchange(value);
    }

    // Writes `wanted` if the value is `expected`, and says if it was.
    [[nodiscard]] auto compare_exchange(T expected, T wanted) const -> bool
    {
      // SAFETY: safe from any thread.
      AU_UNSAFE return m_value.compare_exchange_strong(expected, wanted);
    }

    // The value before. Unlike +, it starts again at the other end if the result does not fit.
    auto fetch_add(T by) const -> T
      requires(std::is_integral_v<T> && !std::is_same_v<T, bool>)
    {
      // SAFETY: safe from any thread.
      AU_UNSAFE return m_value.fetch_add(by);
    }

    auto fetch_sub(T by) const -> T
      requires(std::is_integral_v<T> && !std::is_same_v<T, bool>)
    {
      // SAFETY: safe from any thread.
      AU_UNSAFE return m_value.fetch_sub(by);
    }

private:
    // SAFETY: made to be changed by threads that share it.
    AU_UNSAFE mutable std::atomic<T> m_value{};
  };

  // A small value that const functions may change too, such as a count of how often a cache was asked. It is only
  // copied in and out, so nobody ever borrows it. Only for one thread: use Atomic or Mutex for more.
  template<typename T>
    requires(std::is_trivially_copyable_v<T> && std::is_same_v<T, std::remove_cv_t<T>>)
  class AU_SEND("owns its value", send) Cell
  {
public:
    Cell()
      requires std::is_default_constructible_v<T>
    = default;

    constexpr explicit Cell(T value) : m_value(value)
    {
    }

    ~Cell() = default;
    Cell(const Cell &) = delete;
    auto operator=(const Cell &) -> Cell & = delete;

    [[nodiscard]] auto get() const -> T
    {
      // SAFETY: a copy, so nobody sees a later change through it.
      AU_UNSAFE return m_value;
    }

    auto set(T value) const -> void
    {
      // SAFETY: nobody has a borrow of the value, and no other thread can reach it.
      AU_UNSAFE m_value = value;
    }

private:
    // SAFETY: only copied in and out, and not AU_SYNC.
    AU_UNSAFE mutable T m_value{};
  };
} // namespace au

// A freestanding environment brings its own locks: which one is right depends on what the
// code may block on (a kernel spin lock versus a mutex), so libauxid-core has none. <auxid/kernel.hpp>
// has a Locked<T, Lock> for them.
#if !AUXID_FREESTANDING
export namespace au::detail
{
  // Never 0, and different from that of every other thread that still runs.
  [[nodiscard]] auto this_thread_number() -> usize;
} // namespace au::detail

export namespace au
{
  // A lock on its own. Prefer Mutex<T>, which only gives out what it protects while it is locked. Locking it twice
  // on one thread, or unlocking it on a thread that does not hold it, stops the program.
  class AU_SEND("made to be used by several threads") AU_SYNC("made to be used by several threads") RawMutex
  {
public:
    RawMutex() noexcept = default;
    ~RawMutex() = default;
    RawMutex(const RawMutex &) = delete;
    auto operator=(const RawMutex &) -> RawMutex & = delete;

    auto lock() -> void
    {
      if (is_mine())
        panic("RawMutex::lock: this thread already holds it");
      // SAFETY: the calling thread does not hold it.
      AU_UNSAFE m_handle.lock();
      m_owner.store(detail::this_thread_number(), std::memory_order_relaxed);
    }

    auto unlock() -> void
    {
      if (!is_mine())
        panic("RawMutex::unlock: this thread does not hold it");
      m_owner.store(0, std::memory_order_relaxed);
      // SAFETY: the calling thread holds it.
      AU_UNSAFE m_handle.unlock();
    }

    [[nodiscard]] auto try_lock() -> bool
    {
      // SAFETY: the calling thread does not hold it.
      AU_UNSAFE if (is_mine() || !m_handle.try_lock()) return false;
      m_owner.store(detail::this_thread_number(), std::memory_order_relaxed);
      return true;
    }

private:
    // Relaxed is enough: only the calling thread ever stores its own id, so it always sees whether it did.
    [[nodiscard]] auto is_mine() const -> bool
    {
      return m_owner.load(std::memory_order_relaxed) == detail::this_thread_number();
    }

    // SAFETY: only lock(), try_lock() and unlock() use it.
    AU_UNSAFE std::mutex m_handle{};
    // Not a std::thread::id, so that a lock can be a constinit global.
    std::atomic<usize> m_owner{0};
  };

  template<typename T> class Mutex;

  // The value of a locked Mutex. Unlocks it at the end of its scope, on the thread that locked it.
  template<typename T> class [[nodiscard]] AU_LIFETIME(mutex) MutexGuard
  {
public:
    MutexGuard(const MutexGuard &) = delete;
    auto operator=(const MutexGuard &) -> MutexGuard & = delete;

    ~MutexGuard()
    {
      // SAFETY: locked by Mutex::lock, and the mutex outlives its guard.
      AU_UNSAFE m_mutex.m_lock.unlock();
    }

    [[nodiscard]] auto operator*() -> T &
    {
      // SAFETY: while this guard exists, no other thread reaches the value.
      AU_UNSAFE return m_mutex.m_value;
    }

    [[nodiscard]] auto operator*() const -> const T &
    {
      // SAFETY: as above.
      AU_UNSAFE return m_mutex.m_value;
    }

    [[nodiscard]] auto operator->() -> T *
    {
      // SAFETY: as for operator*.
      AU_UNSAFE return &m_mutex.m_value;
    }

    [[nodiscard]] auto operator->() const -> const T *
    {
      // SAFETY: as for operator*.
      AU_UNSAFE return &m_mutex.m_value;
    }

private:
    friend class Mutex<T>;
    friend class ConditionVariable;

    explicit MutexGuard(const Mutex<T> &AU_IN(mutex) mutex) : m_mutex(mutex)
    {
    }

    const Mutex<T> &AU_IN(mutex) m_mutex;
  };

  // A value that only one thread at a time can use:
  //   Mutex<Vec<int>> numbers;
  //   numbers.lock()->push_back(1);
  // A global one is const, because lock() gives the right to change the value: constinit const Mutex<Settings>
  // g_settings; lock() is const, so threads can share one through an Arc<Mutex<T>>.
  template<typename T>
  class AU_SEND("owns its value", send) AU_SYNC("the lock gives the value to one thread at a time", send) Mutex
  {
public:
    Mutex()
      requires std::is_default_constructible_v<T>
    = default;

    constexpr explicit Mutex(T value) : m_value(std::move(value))
    {
    }

    ~Mutex() = default;
    Mutex(const Mutex &) = delete;
    auto operator=(const Mutex &) -> Mutex & = delete;

    [[nodiscard]] auto lock() const -> MutexGuard<T>
    {
      // SAFETY: the lock is made to be changed by threads that share it.
      AU_UNSAFE m_lock.lock();
      return MutexGuard<T>(*this);
    }

private:
    friend class MutexGuard<T>;
    friend class ConditionVariable;

    // SAFETY: made to be changed by threads that share it.
    AU_UNSAFE mutable RawMutex m_lock{};
    // SAFETY: only reached through a MutexGuard, so by the thread that holds m_lock.
    AU_UNSAFE mutable T m_value{};
  };

  class AU_SEND("made to be used by several threads") AU_SYNC("made to be used by several threads") ConditionVariable
  {
public:
    ConditionVariable() noexcept = default;
    ~ConditionVariable() = default;
    ConditionVariable(const ConditionVariable &) = delete;
    auto operator=(const ConditionVariable &) -> ConditionVariable & = delete;

    auto notify_one() const noexcept -> void
    {
      // SAFETY: safe from any thread.
      AU_UNSAFE m_cv.notify_one();
    }

    auto notify_all() const noexcept -> void
    {
      // SAFETY: safe from any thread.
      AU_UNSAFE m_cv.notify_all();
    }

    auto wait(RawMutex &mutex) const -> void
    {
      // SAFETY: stops the program if the calling thread does not hold the mutex.
      AU_UNSAFE m_cv.wait(mutex);
    }

    template<typename Predicate> auto wait(RawMutex &mutex, Predicate stop_waiting) const -> void
    {
      while (!stop_waiting())
        wait(mutex);
    }

    // Lets other threads have the value until one of them notifies. May also return early.
    template<typename T> auto wait(MutexGuard<T> &guard) const -> void
    {
      // SAFETY: the guard shows that the calling thread holds the mutex, and it does again when this returns.
      AU_UNSAFE m_cv.wait(guard.m_mutex.m_lock);
    }

    // The same, until stop_waiting says so about the value.
    template<typename T, typename Predicate> auto wait(MutexGuard<T> &guard, Predicate stop_waiting) const -> void
    {
      while (!stop_waiting(std::as_const(*guard)))
        wait(guard);
    }

private:
    // SAFETY: made to be changed by threads that share it.
    AU_UNSAFE mutable std::condition_variable_any m_cv{};
  };
} // namespace au
#endif
