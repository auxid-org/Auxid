/*
 * Auxid: The Rigid C++ Platform.
 *
 * Copyright (C) 2026 I-A-S (ias@iasoft.dev)
 * Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
 *
 * SPDX-License-Identifier: Apache-2.0 OR MIT
 * This source code is licensed under the Apache License, Version 2.0, or the MIT License, at your option.
 * Copies of both licenses are in the LICENSE-APACHE and LICENSE-MIT files at the root of this project.
 */

/*
 * Auxid's formatting: the vendored {fmt} 12.2.1 (include/auxid/vendor/fmt, unmodified), in
 * both libauxid and libauxid-core. String::format, fail(fmt, args...) and the Logger format
 * with it, so they take fmt's format syntax.
 *
 * To format a type of your own, include this header and specialize fmt::formatter:
 *
 *   #include <auxid/format.hpp>
 *   template<> struct fmt::formatter<Point> : fmt::formatter<fmt::string_view> { ... };
 *
 * Include fmt only through this header, never <auxid/vendor/fmt/...> directly: the header fixes
 * fmt's configuration (no exceptions, no header-only build, FMT_API = AUXID_API), and every
 * translation unit has to see the same one. fmt's non-template functions are compiled once,
 * into the library, from src/cpp/auxid-fmt.cpp. Header-only, every importer of
 * auxid.containers would emit them too, and GCC on PE/COFF emits their function-local statics
 * outside COMDAT sections, so they collide at link.
 *
 * libauxid-core has no hosted headers, while fmt's formatting engine needs only freestanding
 * ones. The rest of fmt (printing to FILE*, building std::string, std::system_error, locales)
 * is in the same headers and has to compile, so in libauxid-core this header compiles it
 * without patching fmt:
 *
 * - FMT_MODULE stops fmt including any headers of its own. This header includes the freestanding
 *   ones fmt needs instead.
 * - While fmt's headers are read, the name std is a macro for auxid_fmt_std. That namespace
 *   re-exports ::std, so fmt finds every freestanding name it uses, and adds stand-ins for the
 *   hosted ones: std::string, std::allocator, std::system_error, the stdio functions. The
 *   stand-ins compile fmt's hosted code paths and fail through auxid_panic if one ever runs.
 *   Auxid never calls them: String::format writes into an au::String.
 * - FILE, stdout, stderr, errno, malloc and free are redirected the same way. fmt's own heap use
 *   (memory_buffer, very long float conversions) goes to auxid_heap_alloc and auxid_heap_free.
 * - FMT_THROW and fmt's assertion handler call auxid_panic.
 *
 * Every redirected name is saved with push_macro and restored afterwards; only fmt's own FMT_
 * configuration macros stay defined. fmt passes doubles in floating-point registers, so it is
 * not available to a libauxid-core target compiled without them (AUXID_HAS_FP_REGISTERS).
 */

#pragma once

#include <auxid/macros.hpp>
#include <auxid/validator.hpp>

// The configuration every translation unit shares. Without exceptions, an invalid format string
// or argument reports and aborts in libauxid, and panics in libauxid-core.
#define FMT_API AUXID_API
#define FMT_USE_EXCEPTIONS 0

#if !AUXID_FREESTANDING
#  include <auxid/vendor/fmt/format.h>
#  ifdef AUXID_FMT_IMPLEMENTATION
#    include <auxid/vendor/fmt/format-inl.h>
#  endif
#elif !AUXID_HAS_FP_REGISTERS
#  error "fmt needs floating-point registers, and this target is compiled without them. See docs/FREESTANDING.md."
#else

#  include <auxid/freestanding.hpp>

#  include <bit>
#  include <cstddef>
#  include <cstdint>
#  include <iterator>
#  include <limits>
#  include <new>
#  include <string_view>
#  include <type_traits>
#  include <utility>

#  include <float.h>
#  include <limits.h>
#  include <stddef.h>
#  include <stdint.h>
#  include <string.h>

#  if defined(_MSC_VER)
#    include <intrin.h> // fmt/format.h: _BitScanReverse, _umul128
#  endif

[[noreturn]] inline auto auxid_fmt_fail(const char *what) noexcept -> void
{
  // SAFETY: both strings are null-terminated, and auxid_panic does not return.
  AU_UNSAFE ::auxid_panic(what, "fmt", 0);
}

struct auxid_fmt_FILE;
inline auxid_fmt_FILE *auxid_fmt_stdout = nullptr;
inline auxid_fmt_FILE *auxid_fmt_stderr = nullptr;
inline int auxid_fmt_errno = 0;

// fmt's print and report functions call these, both as std::fwrite and as plain fwrite.
// SAFETY: never looks at its variable arguments.
AU_UNSAFE [[noreturn]] inline auto auxid_fmt_fprintf(auxid_fmt_FILE *, const char *, ...) -> int
{
  auxid_fmt_fail("fmt: there is no stdio in libauxid-core");
}

[[noreturn]] inline auto auxid_fmt_fwrite(const void *, size_t, size_t, auxid_fmt_FILE *) -> size_t
{
  auxid_fmt_fail("fmt: there is no stdio in libauxid-core");
}

[[noreturn]] inline auto auxid_fmt_fputc(int, auxid_fmt_FILE *) -> int
{
  auxid_fmt_fail("fmt: there is no stdio in libauxid-core");
}

[[noreturn]] inline auto auxid_fmt_fputs(const char *, auxid_fmt_FILE *) -> int
{
  auxid_fmt_fail("fmt: there is no stdio in libauxid-core");
}

[[noreturn]] inline auto auxid_fmt_fflush(auxid_fmt_FILE *) -> int
{
  auxid_fmt_fail("fmt: there is no stdio in libauxid-core");
}

[[noreturn]] inline auto auxid_fmt_abort() -> void
{
  auxid_fmt_fail("fmt: abort");
}

// free() is not told the size, so each block records it for auxid_heap_free.
inline auto auxid_fmt_malloc(size_t size) noexcept -> void *
{
  constexpr size_t header = alignof(max_align_t);
  if (size > SIZE_MAX - header)
    return nullptr;
  // SAFETY: the block holds the header and size more bytes, and a size fits in the header.
  AU_UNSAFE
  {
    auto *base = static_cast<unsigned char *>(::auxid_heap_alloc(size + header, header));
    if (!base)
      return nullptr;
    memcpy(base, &size, sizeof(size));
    return base + header;
  }
}

AU_NEEDS_TRUSTED("p came from auxid_fmt_malloc, and is freed once")

inline auto auxid_fmt_free(void *p) noexcept -> void
{
  if (!p)
    return;
  constexpr size_t header = alignof(max_align_t);
  // SAFETY: p came from auxid_fmt_malloc, so the header with its size is right before it.
  AU_UNSAFE
  {
    auto *base = static_cast<unsigned char *>(p) - header;
    size_t size = 0;
    memcpy(&size, base, sizeof(size));
    ::auxid_heap_free(base, size + header, header);
  }
}

AU_PROFILE(trusted, "stands in for the parts of std that fmt names, and only fmt uses it");

namespace auxid_fmt_std
{
  using namespace ::std;

  // fmt specializes std::iterator_traits for its appender. Under the macro that specialization
  // lands in this namespace, so it needs a primary template of its own here.
  template<typename T> struct iterator_traits : ::std::iterator_traits<T>
  {
  };

  // fmt's buffers use fmt::detail::allocator (on malloc/free above). std::allocator is only named
  // as the default for std::string.
  template<typename T> struct allocator
  {
    using value_type = T;
    allocator() = default;

    template<typename U> constexpr allocator(const allocator<U> &) noexcept
    {
    }

    [[noreturn]] auto allocate(size_t) -> T *
    {
      auxid_fmt_fail("fmt: std::allocator is not available in libauxid-core");
    }

    auto deallocate(T *, size_t) -> void
    {
    }

    template<typename U> friend constexpr auto operator==(const allocator &, const allocator<U> &) -> bool
    {
      return true;
    }
  };

  // What fmt asks of std::allocator_traits: max_size and whether moves carry the allocator.
  template<typename A> struct allocator_traits
  {
    using allocator_type = A;
    using value_type = typename A::value_type;

private:
    template<typename B> static auto propagate(int) -> typename B::propagate_on_container_move_assignment;
    template<typename B> static auto propagate(...) -> false_type;

public:
    using propagate_on_container_move_assignment = decltype(propagate<A>(0));

    static constexpr auto max_size(const A &) noexcept -> size_t
    {
      return SIZE_MAX / sizeof(value_type);
    }
  };

  // fmt returns std::string from fmt::format, fmt::to_string and locale grouping, none of which
  // libauxid-core offers. This compiles those functions; running one fails.
  template<typename C, typename Traits = char_traits<C>, typename A = allocator<C>> class basic_string
  {
public:
    using value_type = C;
    using traits_type = Traits;
    using allocator_type = A;
    using size_type = size_t;
    using iterator = C *;
    using const_iterator = const C *;

    basic_string() = default;

    basic_string(const C *)
    {
      unavailable();
    }

    basic_string(const C *, size_t)
    {
      unavailable();
    }

    basic_string(size_t, C)
    {
      unavailable();
    }

    basic_string(basic_string_view<C, Traits>)
    {
      unavailable();
    }

    auto data() const -> const C *
    {
      return nullptr;
    }

    auto data() -> C *
    {
      return nullptr;
    }

    auto c_str() const -> const C *
    {
      return nullptr;
    }

    auto size() const -> size_t
    {
      return 0;
    }

    auto length() const -> size_t
    {
      return 0;
    }

    auto max_size() const -> size_t
    {
      return 0;
    }

    auto empty() const -> bool
    {
      return true;
    }

    auto begin() const -> const C *
    {
      return nullptr;
    }

    auto end() const -> const C *
    {
      return nullptr;
    }

    auto back() const -> const C &
    {
      unavailable();
    }

    auto operator[](size_t) const -> const C &
    {
      unavailable();
    }

    auto operator[](size_t) -> C &
    {
      unavailable();
    }

    auto resize(size_t) -> void
    {
      unavailable();
    }

    auto assign(const C *) -> basic_string &
    {
      unavailable();
    }

    auto assign(const C *, size_t) -> basic_string &
    {
      unavailable();
    }

    auto assign(size_t, C) -> basic_string &
    {
      unavailable();
    }

    operator basic_string_view<C, Traits>() const
    {
      return {};
    }

private:
    [[noreturn]] static auto unavailable() -> void
    {
      auxid_fmt_fail("fmt: std::string is not available in libauxid-core");
    }
  };

  using string = basic_string<char>;
  using wstring = basic_string<wchar_t>;

  // fmt constructs these only as FMT_THROW's argument, which FMT_THROW below discards unevaluated.
  struct runtime_error
  {
    explicit runtime_error(const char *)
    {
    }

    template<typename C> explicit runtime_error(const basic_string<C> &)
    {
    }

    auto what() const noexcept -> const char *
    {
      return "fmt error";
    }
  };

  struct bad_alloc
  {
    auto what() const noexcept -> const char *
    {
      return "bad_alloc";
    }
  };

  struct error_category
  {
  };

  inline auto generic_category() noexcept -> const error_category &AU_IN(static)
  {
    static const error_category category;
    return category;
  }

  struct error_code
  {
    error_code() = default;

    error_code(int, const error_category &)
    {
    }
  };

  struct system_error : runtime_error
  {
    system_error(error_code, const char *) : runtime_error("")
    {
    }

    template<typename C> system_error(error_code, const basic_string<C> &) : runtime_error("")
    {
    }

    system_error(int, const error_category &, const char *) : runtime_error("")
    {
    }
  };

  // <cmath>, which is hosted, for the three classifications fmt's float formatting uses.
#  if defined(__GNUC__) || defined(__clang__)
  template<typename T> constexpr auto signbit(T x) noexcept -> bool
  {
    return __builtin_signbit(x);
  }

  template<typename T> constexpr auto isfinite(T x) noexcept -> bool
  {
    return __builtin_isfinite(x);
  }

  template<typename T> constexpr auto isnan(T x) noexcept -> bool
  {
    return __builtin_isnan(x);
  }
#  else
  // MSVC: long double is double.
  constexpr auto signbit(double x) noexcept -> bool
  {
    return (bit_cast<uint64_t>(x) >> 63) != 0;
  }

  constexpr auto signbit(float x) noexcept -> bool
  {
    return (bit_cast<uint32_t>(x) >> 31) != 0;
  }

  constexpr auto signbit(long double x) noexcept -> bool
  {
    return signbit(static_cast<double>(x));
  }

  template<typename T> constexpr auto isnan(T x) noexcept -> bool
  {
    return x != x;
  }

  template<typename T> constexpr auto isfinite(T x) noexcept -> bool
  {
    return !isnan(x - x);
  }
#  endif

  // <cstdio> and <cstdlib>, as named std::fwrite and so on (see the macros below).
  using ::auxid_fmt_abort;
  using ::auxid_fmt_fflush;
  using ::auxid_fmt_FILE;
  using ::auxid_fmt_fprintf;
  using ::auxid_fmt_fputc;
  using ::auxid_fmt_fputs;
  using ::auxid_fmt_fwrite;
} // namespace auxid_fmt_std

#  pragma push_macro("std")
#  pragma push_macro("FILE")
#  pragma push_macro("stdout")
#  pragma push_macro("stderr")
#  pragma push_macro("errno")
#  pragma push_macro("malloc")
#  pragma push_macro("free")
#  pragma push_macro("fprintf")
#  pragma push_macro("fwrite")
#  pragma push_macro("fputc")
#  pragma push_macro("fputs")
#  pragma push_macro("fflush")
#  pragma push_macro("abort")
#  pragma push_macro("EOF")
#  undef std
#  undef FILE
#  undef stdout
#  undef stderr
#  undef errno
#  undef malloc
#  undef free
#  undef fprintf
#  undef fwrite
#  undef fputc
#  undef fputs
#  undef fflush
#  undef abort
#  define std auxid_fmt_std
#  define FILE auxid_fmt_FILE
#  define stdout auxid_fmt_stdout
#  define stderr auxid_fmt_stderr
#  define errno auxid_fmt_errno
#  define malloc auxid_fmt_malloc
#  define free auxid_fmt_free
#  define fprintf auxid_fmt_fprintf
#  define fwrite auxid_fmt_fwrite
#  define fputc auxid_fmt_fputc
#  define fputs auxid_fmt_fputs
#  define fflush auxid_fmt_fflush
#  define abort auxid_fmt_abort
#  ifndef EOF
#    define EOF (-1) // format-inl.h's FILE reader; <cstdio> isn't freestanding
#  endif

#  define FMT_MODULE
#  define FMT_USE_LOCALE 0
#  define FMT_CUSTOM_ASSERT_FAIL
#  define FMT_USE_WRITE_CONSOLE // no Windows console code
#  define FMT_THROW(x) ::auxid_fmt_fail("fmt: invalid format string or argument")

#  if defined(__GNUC__) || defined(__clang__)
#    pragma GCC diagnostic push
// fmt/format-inl.h's report_error ignores its message once FMT_THROW is ours.
#    pragma GCC diagnostic ignored "-Wunused-parameter"
#  endif
#  include <auxid/vendor/fmt/format.h>
#  ifdef AUXID_FMT_IMPLEMENTATION
#    include <auxid/vendor/fmt/format-inl.h>
#  endif
#  if defined(__GNUC__) || defined(__clang__)
#    pragma GCC diagnostic pop
#  endif

FMT_BEGIN_NAMESPACE
FMT_NORETURN inline auto assert_fail(const char *, int, const char *message) -> void
{
  ::auxid_fmt_fail(message);
}

FMT_END_NAMESPACE

#  pragma pop_macro("EOF")
#  pragma pop_macro("abort")
#  pragma pop_macro("fflush")
#  pragma pop_macro("fputs")
#  pragma pop_macro("fputc")
#  pragma pop_macro("fwrite")
#  pragma pop_macro("fprintf")
#  pragma pop_macro("free")
#  pragma pop_macro("malloc")
#  pragma pop_macro("errno")
#  pragma pop_macro("stderr")
#  pragma pop_macro("stdout")
#  pragma pop_macro("FILE")
#  pragma pop_macro("std")

#endif // AUXID_FREESTANDING
