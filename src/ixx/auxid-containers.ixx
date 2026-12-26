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

#include <atomic>
#include <bit>
#include <compare>
#include <concepts>
#include <functional>
#include <iterator>
#include <limits>
#include <memory>
#include <new>
#include <optional>
#include <ranges>
#include <source_location>
#include <span>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>

#if !AUXID_FREESTANDING
#  include <algorithm>
#  include <variant>
#  include <string>
#  include <vector>
#endif

// String::format formats with the vendored {fmt} in both libraries. fmt's argument handling
// passes doubles, so a libauxid-core target without floating-point registers goes without it.
#if !AUXID_FREESTANDING || AUXID_HAS_FP_REGISTERS
#  include <auxid/format.hpp>
#endif

#if AUXID_FREESTANDING
// wyhash reads its input with small fixed-size memcpy calls. -ffreestanding implies
// -fno-builtin, which would turn each one into a real call; the builtin keeps them inline.
#  include <string.h>
#  define memcpy __builtin_memcpy
#  include <wyhash/wyhash.h>
#  undef memcpy
#else
#  include <wyhash/wyhash.h>
#endif

// The SwissTable probe uses SIMD when the architecture has it and the compiler may use it.
// Kernels often build without vector registers (-mno-sse2, -mgeneral-regs-only); the
// compiler then leaves __SSE2__ / __ARM_NEON undefined and the scalar probe is used.
#if !defined(AUXID_DISABLE_HASHMAP_SIMD)
#  if defined(AUXID_HAS_SSE2) && defined(__SSE2__)
#    define AUXID_HASHMAP_SSE2 1
#  elif defined(AUXID_HAS_NEON) && defined(__ARM_NEON)
#    define AUXID_HASHMAP_NEON 1
#  elif defined(AUXID_HAS_WASM_SIMD128) && defined(__wasm_simd128__)
#    define AUXID_HASHMAP_WASM_SIMD128 1
#  endif
#endif

#if defined(AUXID_HASHMAP_SSE2)
#  include <emmintrin.h>
#elif defined(AUXID_HASHMAP_NEON)
#  include <arm_neon.h>
#elif defined(AUXID_HASHMAP_WASM_SIMD128)
#  include <wasm_simd128.h>
#endif

export module auxid.containers;

export import auxid.core;
export import auxid.memory;

static_assert(std::endian::native == std::endian::little,
              "Auxid String SSO is designed for Little-Endian architectures.");

export namespace au::containers
{
  template<typename T> using Span = std::span<T>;
  template<typename T1, typename T2> using Pair = std::pair<T1, T2>;
} // namespace au::containers

export namespace au
{
  template<typename T> using Span = std::span<T>;
  template<typename T1, typename T2> using Pair = std::pair<T1, T2>;
} // namespace au

// Re-export non-member iterator and container operators from the global module fragment so
// importers of auxid.containers can use range-for, comparisons, and pointer arithmetic on
// std::vector (au::Vec), std::span (au::Span), std::pair (au::Pair), and std::reverse_iterator
// without having to #include <vector>/<iterator> themselves (C++20 GMF pruning).
//
// - libstdc++ < 16 defines __gnu_cxx::__normal_iterator operators as non-friend free functions
//   in namespace __gnu_cxx (libstdc++ 16+ made them hidden friends, removing them from __gnu_cxx).
#if !AUXID_FREESTANDING && defined(__GLIBCXX__) && (!defined(_GLIBCXX_RELEASE) || _GLIBCXX_RELEASE < 16)
export namespace __gnu_cxx
{
  using __gnu_cxx::operator==;
#  if defined(__cpp_lib_three_way_comparison)
  using __gnu_cxx::operator<=>;
#  else
  using __gnu_cxx::operator!=;
  using __gnu_cxx::operator<;
  using __gnu_cxx::operator>;
  using __gnu_cxx::operator<=;
  using __gnu_cxx::operator>=;
#  endif
  using __gnu_cxx::operator+;
  using __gnu_cxx::operator-;
} // namespace __gnu_cxx
#endif

export namespace std
{
  using std::operator==;
#if defined(__cpp_lib_three_way_comparison)
  using std::operator<=>;
#else
  using std::operator!=;
  using std::operator<;
  using std::operator>;
  using std::operator<=;
  using std::operator>=;
#endif
  using std::operator+;
  using std::operator-;
} // namespace std

export namespace au
{
#if defined(__cpp_lib_hardware_interference_size)
  inline constexpr usize CACHE_LINE_SIZE = std::hardware_destructive_interference_size;
#else
  inline constexpr usize CACHE_LINE_SIZE = 64;
#endif
} // namespace au

export namespace au
{
  struct StringView;
  class SplitView;

  // What StringView's split(), split_at_any_of(), split_whitespace() and lines() look for.
  enum class SplitAt : u8
  {
    Text,
    AnyChar,
    Space,
    LineBreak,
  };
} // namespace au

namespace au
{
  namespace internal
  {
    // Each helper has a plain loop for constant evaluation, where the C functions behind
    // au::compiler cannot run, so StringView works in constant expressions.
    AU_NEEDS_TRUSTED("both have n readable chars")

    constexpr auto compare(const char *s1, const char *s2, usize n) -> int
    {
      if (n == 0)
        return 0;
      if (std::is_constant_evaluated())
      {
        for (usize i = 0; i < n; ++i)
        {
          // SAFETY: the caller passes n readable chars on both sides.
          AU_UNSAFE const auto a = static_cast<unsigned char>(s1[i]);
          // SAFETY: as above.
          AU_UNSAFE const auto b = static_cast<unsigned char>(s2[i]);
          if (a != b)
            return a < b ? -1 : 1;
        }
        return 0;
      }
      // SAFETY: the caller passes n readable chars on both sides.
      AU_UNSAFE return compiler::memcmp(s1, s2, n);
    }

    constexpr auto length(AU_NULL_TERMINATED const char *s) -> usize
    {
      if (std::is_constant_evaluated())
      {
        for (usize n = 0;; ++n)
        {
          // SAFETY: the caller passes a null-terminated string, and n stops at its terminator.
          AU_UNSAFE const char c = s[n];
          if (c == '\0')
            return n;
        }
      }
      return compiler::strlen(s);
    }

    AU_NEEDS_TRUSTED("p has n readable chars") constexpr auto find(const char *p, usize n, char c) -> const char *
    {
      if (std::is_constant_evaluated())
      {
        for (usize i = 0; i < n; ++i)
        {
          // SAFETY: the caller passes n readable chars, and i < n.
          AU_UNSAFE if (p[i] == c) return p + i;
        }
        return nullptr;
      }
      // SAFETY: memchr returns null or a pointer into p, which points at chars.
      AU_UNSAFE return static_cast<const char *>(compiler::memchr(p, c, n));
    }

    AU_NEEDS_TRUSTED("both have as many readable chars as given")

    constexpr auto search_substring(const char *haystack, usize h_len, const char *needle, usize n_len, usize pos)
        -> usize
    {
      if (n_len == 0)
        return pos <= h_len ? pos : static_cast<usize>(-1);
      if (pos >= h_len)
        return static_cast<usize>(-1);
      // A needle longer than the haystack can never match — and h_len - n_len
      // would underflow into a near-SIZE_MAX loop bound (out-of-bounds reads).
      if (n_len > h_len)
        return static_cast<usize>(-1);

      const usize last_possible = h_len - n_len;
      if (pos > last_possible)
        return static_cast<usize>(-1);

      for (usize i = pos; i <= last_possible; ++i)
      {
        // SAFETY: i <= h_len - n_len and n_len > 0, so every read stays inside the two strings.
        AU_UNSAFE if (haystack[i] == needle[0])
        {
          if (compare(haystack + i + 1, needle + 1, n_len - 1) == 0)
          {
            return i;
          }
        }
      }
      return static_cast<usize>(-1);
    }

    // Whether c is one of the chars of set.
    AU_NEEDS_TRUSTED("set has n readable chars") constexpr auto in_set(const char *set, usize n, char c) -> bool
    {
      for (usize i = 0; i < n; ++i)
      {
        // SAFETY: the caller passes n readable chars, and i < n.
        AU_UNSAFE const char member = set[i];
        if (member == c)
          return true;
      }
      return false;
    }
  } // namespace internal
} // namespace au

export namespace au
{
  struct AU_SEND("reads characters that nobody changes") AU_SYNC("reads characters that nobody changes")
      AU_SORTABLE("compares bytes from the first to the last") AU_LIFETIME(text) StringView
  {
    static constexpr usize npos = static_cast<usize>(-1);

    constexpr StringView() = default;

    AU_NEEDS_TRUSTED("s points at l readable chars")

    constexpr StringView(const char *AU_IN(text) s, usize l) : m_ptr(s), m_len(l)
    {
    }

    AU_IMPLICIT constexpr StringView(AU_NULL_TERMINATED const char *AU_IN(text) s)
        : m_ptr(s), m_len(s ? internal::length(s) : 0)
    {
    }

    AU_IMPLICIT constexpr StringView(containers::Span<const char> AU_IN(text) span)
        : m_ptr(span.data()), m_len(span.size())
    {
    }

    AU_IMPLICIT constexpr StringView(std::string_view AU_IN(text) sv) : m_ptr(sv.data()), m_len(sv.size())
    {
    }

public:
    using value_type = char;
    using size_type = usize;
    using difference_type = isize;
    using iterator = const char *;
    using const_iterator = const char *;
    using reverse_iterator = std::reverse_iterator<const_iterator>;

    constexpr auto operator[](usize i) const -> char
    {
      if AU_UNLIKELY (i >= m_len)
        panic("StringView index out of bounds");
      // SAFETY: m_ptr points at m_len readable chars (the caller's promise at construction), and i is below it.
      AU_UNSAFE return m_ptr[i];
    }

    // Like v[i], without the bounds check.
    AU_NEEDS_TRUSTED("i is below size()") [[nodiscard]] constexpr auto get_unchecked(usize i) const -> char
    {
      AU_REQUIRES(i < size());
      // SAFETY: the caller keeps i below size().
      AU_UNSAFE return m_ptr[i];
    }

    [[nodiscard]] constexpr auto data() const -> const char *AU_IN(text)
    {
      return m_ptr;
    }

    [[nodiscard]] constexpr auto size() const -> usize
    {
      return m_len;
    }

    [[nodiscard]] constexpr auto empty() const -> bool
    {
      return m_len == 0;
    }

    [[nodiscard]] constexpr auto begin() const noexcept -> const char *AU_IN(text)
    {
      return m_ptr;
    }

    [[nodiscard]] constexpr auto end() const noexcept -> const char *AU_IN(text)
    {
      // SAFETY: m_ptr points at m_len readable chars (the caller's promise at construction).
      AU_UNSAFE return m_ptr + m_len;
    }

    [[nodiscard]] constexpr auto cbegin() const noexcept -> const char *AU_IN(text)
    {
      return begin();
    }

    [[nodiscard]] constexpr auto cend() const noexcept -> const char *AU_IN(text)
    {
      return end();
    }

    // SAFETY: begin and end belong to the same chars.
    AU_UNSAFE [[nodiscard]] constexpr auto rbegin() const noexcept -> reverse_iterator
    {
      return reverse_iterator(end());
    }

    // SAFETY: begin and end belong to the same chars.
    AU_UNSAFE [[nodiscard]] constexpr auto rend() const noexcept -> reverse_iterator
    {
      return reverse_iterator(begin());
    }

    // SAFETY: begin and end belong to the same chars.
    AU_UNSAFE [[nodiscard]] constexpr auto crbegin() const noexcept -> reverse_iterator
    {
      return rbegin();
    }

    // SAFETY: begin and end belong to the same chars.
    AU_UNSAFE [[nodiscard]] constexpr auto crend() const noexcept -> reverse_iterator
    {
      return rend();
    }

    [[nodiscard]] constexpr auto back() const -> char
    {
      if AU_UNLIKELY (m_len == 0)
        panic("Called back() on empty StringView");
      // SAFETY: m_ptr points at m_len readable chars (the caller's promise at construction), and m_len is not 0.
      AU_UNSAFE return m_ptr[m_len - 1];
    }

    [[nodiscard]] constexpr auto find(char c, usize pos = 0) const -> usize
    {
      if (pos >= m_len)
        return npos;
      // SAFETY: pos < m_len was checked above.
      AU_UNSAFE const char *res = internal::find(m_ptr + pos, m_len - pos, c);
      // SAFETY: res is null or points into the view.
      AU_UNSAFE return res ? static_cast<usize>(res - m_ptr) : npos;
    }

    [[nodiscard]] constexpr auto find(StringView v, usize pos = 0) const -> usize
    {
      // SAFETY: both views point at that many readable chars.
      AU_UNSAFE return internal::search_substring(m_ptr, m_len, v.data(), v.size(), pos);
    }

    [[nodiscard]] constexpr auto find(AU_NULL_TERMINATED const char *s, usize pos = 0) const -> usize
    {
      return find(StringView(s), pos);
    }

    constexpr auto operator==(StringView other) const -> bool
    {
      if (m_len != other.m_len)
        return false;
      // SAFETY: both views have m_len chars.
      AU_UNSAFE return internal::compare(m_ptr, other.m_ptr, m_len) == 0;
    }

    // By the values of the bytes, as unsigned numbers. A text comes before a longer one that starts with it.
    constexpr auto operator<=>(StringView other) const -> std::strong_ordering
    {
      // SAFETY: both views have at least that many chars.
      AU_UNSAFE const int order = internal::compare(m_ptr, other.m_ptr, m_len < other.m_len ? m_len : other.m_len);
      return order != 0 ? order <=> 0 : m_len <=> other.m_len;
    }

    AU_IMPLICIT constexpr operator containers::Span<const char>() const
    {
      // SAFETY: m_ptr points at m_len readable chars (the caller's promise at construction).
      AU_UNSAFE return containers::Span<const char>(m_ptr, m_len);
    }

    [[nodiscard]] constexpr auto substr(usize pos, usize count = npos) const -> StringView AU_IN(text)
    {
      if (pos >= m_len)
        return StringView();
      usize rcount = (count > m_len - pos) ? (m_len - pos) : count;
      // SAFETY: pos < m_len was checked above, and rcount stops at the end.
      AU_UNSAFE return StringView(m_ptr + pos, rcount);
    }

    [[nodiscard]] constexpr auto starts_with(StringView prefix) const -> bool
    {
      if (prefix.size() > m_len)
        return false;
      // SAFETY: both views have at least prefix.size() chars.
      AU_UNSAFE return internal::compare(m_ptr, prefix.data(), prefix.size()) == 0;
    }

    [[nodiscard]] constexpr auto ends_with(StringView suffix) const -> bool
    {
      if (suffix.size() > m_len)
        return false;
      // SAFETY: suffix.size() <= m_len was checked above.
      AU_UNSAFE return internal::compare(m_ptr + m_len - suffix.size(), suffix.data(), suffix.size()) == 0;
    }

    [[nodiscard]] constexpr auto contains(char c) const -> bool
    {
      return find(c) != npos;
    }

    [[nodiscard]] constexpr auto contains(StringView v) const -> bool
    {
      return find(v) != npos;
    }

    // The first char at or after pos that is one of set's chars, or npos.
    [[nodiscard]] constexpr auto find_first_of(StringView set, usize pos = 0) const -> usize
    {
      for (usize i = pos; i < m_len; ++i)
        // SAFETY: set points at set.size() readable chars.
        AU_UNSAFE if (internal::in_set(set.data(), set.size(), (*this)[i])) return i;
      return npos;
    }

    // The first char at or after pos that is none of set's chars, or npos.
    [[nodiscard]] constexpr auto find_first_not_of(StringView set, usize pos = 0) const -> usize
    {
      for (usize i = pos; i < m_len; ++i)
        // SAFETY: set points at set.size() readable chars.
        AU_UNSAFE if (!internal::in_set(set.data(), set.size(), (*this)[i])) return i;
      return npos;
    }

    // The last char at or before pos that is one of set's chars, or npos.
    [[nodiscard]] constexpr auto find_last_of(StringView set, usize pos = npos) const -> usize
    {
      for (usize i = (pos < m_len ? pos + 1 : m_len); i-- > 0;)
        // SAFETY: set points at set.size() readable chars.
        AU_UNSAFE if (internal::in_set(set.data(), set.size(), (*this)[i])) return i;
      return npos;
    }

    // The last char at or before pos that is none of set's chars, or npos.
    [[nodiscard]] constexpr auto find_last_not_of(StringView set, usize pos = npos) const -> usize
    {
      for (usize i = (pos < m_len ? pos + 1 : m_len); i-- > 0;)
        // SAFETY: set points at set.size() readable chars.
        AU_UNSAFE if (!internal::in_set(set.data(), set.size(), (*this)[i])) return i;
      return npos;
    }

    // The view without leading and trailing chars from set (by default ASCII whitespace).
    [[nodiscard]] constexpr auto trim(StringView set = " \t\n\v\f\r") const -> StringView AU_IN(text)
    {
      const usize first = find_first_not_of(set);
      if (first == npos)
        return StringView();
      // SAFETY: first < m_len, and the last kept char is at or after it.
      AU_UNSAFE return StringView(m_ptr + first, find_last_not_of(set) - first + 1);
    }

    // The parts between the separators, also the empty ones: "a, b".split(", ") gives "a", "b", and
    // "a,,b,".split(",") gives "a", "", "b", "". An empty separator is never found.
    // Like the three below, it gives views into this text, one after the other:
    //   for (const StringView field : line.split(",")) ...
    [[nodiscard]] constexpr auto split(StringView AU_IN(text) separator) const -> SplitView AU_IN(text);

    // As split(), but each of these characters is a separator: "a=1;b".split_at_any_of("=;") gives "a", "1", "b".
    [[nodiscard]] constexpr auto split_at_any_of(StringView AU_IN(text) separators) const -> SplitView AU_IN(text);

    // The parts between spaces, tabs and line breaks. None of them is empty: "  a  b " gives "a", "b".
    [[nodiscard]] constexpr auto split_whitespace() const -> SplitView AU_IN(text);

    // The lines, without their line breaks, which are "\n" or "\r\n". Empty lines are there too, but nothing comes
    // after the last line break: "a\n\nb\n" gives "a", "", "b".
    [[nodiscard]] constexpr auto lines() const -> SplitView AU_IN(text);

private:
    const char *AU_IN(text) m_ptr = nullptr;
    usize m_len = 0;
  };
} // namespace au

// Declared before anything below asks whether StringView is a borrowed range.
template<> inline constexpr bool std::ranges::enable_borrowed_range<au::StringView> = true;

export namespace au
{

  // The result of StringView's split(), split_at_any_of(), split_whitespace() and lines(): a forward range of
  // StringView, ending at std::default_sentinel.
  class AU_SEND("reads characters that nobody changes") AU_SYNC("reads characters that nobody changes")
      AU_LIFETIME(text) SplitView
  {
public:
    class AU_LIFETIME(text) Iterator
    {
  public:
      using value_type = StringView;
      using difference_type = isize;

      constexpr Iterator() = default;

      constexpr auto operator*() const -> StringView AU_IN(text)
      {
        return m_token;
      }

      constexpr auto operator++() -> Iterator AU_IN(text) &
      {
        advance();
        return *this;
      }

      constexpr auto operator++(int) -> Iterator AU_IN(text)
      {
        Iterator before = *this;
        advance();
        return before;
      }

      constexpr auto operator==(const Iterator &other) const -> bool
      {
        return m_done == other.m_done && (m_done || m_next == other.m_next);
      }

      constexpr auto operator==(std::default_sentinel_t) const -> bool
      {
        return m_done;
      }

  private:
      friend class SplitView;

      constexpr Iterator(StringView AU_IN(text) text, StringView AU_IN(text) separator, SplitAt at)
          : m_text(text), m_separator(separator), m_at(at), m_done(false)
      {
        advance();
      }

      constexpr auto advance() -> void
      {
        if (m_at == SplitAt::Space)
          m_next = m_text.find_first_not_of(m_separator, m_next);
        // Past the end, or npos: the part that ended the text has been given. A last line may also end at the end.
        if (m_next > m_text.size() || (m_at == SplitAt::LineBreak && m_next == m_text.size()))
        {
          m_done = true;
          return;
        }
        const bool whole = m_at == SplitAt::Text || m_at == SplitAt::LineBreak;
        const usize found = whole && m_separator.empty() ? StringView::npos
                            : whole                      ? m_text.find(m_separator, m_next)
                                                         : m_text.find_first_of(m_separator, m_next);
        const usize end = found == StringView::npos ? m_text.size() : found;
        // SAFETY: m_next <= end <= m_text.size().
        AU_UNSAFE m_token = StringView(m_text.data() + m_next, end - m_next);
        if (m_at == SplitAt::LineBreak && found != StringView::npos && m_token.ends_with("\r"))
          m_token = m_token.substr(0, m_token.size() - 1);
        m_next = end + (whole && found != StringView::npos ? m_separator.size() : 1);
      }

      StringView AU_IN(text) m_text;
      StringView AU_IN(text) m_separator;
      StringView AU_IN(text) m_token;
      usize m_next = 0;
      SplitAt m_at = SplitAt::Text;
      // Default-constructed iterators are past the end.
      bool m_done = true;
    };

    constexpr SplitView(StringView AU_IN(text) text, StringView AU_IN(text) separator, SplitAt at)
        : m_text(text), m_separator(separator), m_at(at)
    {
    }

    [[nodiscard]] constexpr auto begin() const -> Iterator AU_IN(text)
    {
      return Iterator(m_text, m_separator, m_at);
    }

    [[nodiscard]] constexpr auto end() const -> std::default_sentinel_t
    {
      return std::default_sentinel;
    }

private:
    StringView AU_IN(text) m_text;
    StringView AU_IN(text) m_separator;
    SplitAt m_at;
  };

  constexpr auto StringView::split(StringView AU_IN(text) separator) const -> SplitView AU_IN(text)
  {
    return SplitView(*this, separator, SplitAt::Text);
  }

  constexpr auto StringView::split_at_any_of(StringView AU_IN(text) separators) const -> SplitView AU_IN(text)
  {
    return SplitView(*this, separators, SplitAt::AnyChar);
  }

  constexpr auto StringView::split_whitespace() const -> SplitView AU_IN(text)
  {
    return SplitView(*this, " \t\n\v\f\r", SplitAt::Space);
  }

  constexpr auto StringView::lines() const -> SplitView AU_IN(text)
  {
    return SplitView(*this, "\n", SplitAt::LineBreak);
  }

  auto hash_string_view(StringView sv) -> u64
  {
    // SAFETY: a view points at size() readable chars.
    AU_UNSAFE return ::wyhash(sv.data(), sv.size(), 0, ::_wyp);
  }
} // namespace au

namespace au::detail
{
  template<typename T> inline constexpr bool IS_STD_STRING = false;
#if !AUXID_FREESTANDING
  template<> inline constexpr bool IS_STD_STRING<std::string> = true;
#endif

#if !AUXID_FREESTANDING || AUXID_HAS_FP_REGISTERS
  // Passes string-like arguments (anything with data() and size(), Auxid's strings included) to
  // fmt as fmt::string_view, which fmt formats natively: same output, width, fill and precision
  // included, without going through a formatter specialization. (MSVC 19.44 crashed generating
  // code for fmt's custom-formatter path over au::String in a module interface.)
  template<typename T>
  concept FormatsAsText = requires(const T &v) {
    { v.data() } -> std::convertible_to<const char *>;
    { v.size() } -> std::same_as<usize>;
  } && !IS_STD_STRING<T> && !std::is_pointer_v<T>;

  // The return type is written out, because Clang 23.1.7 on Windows crashes on a deduced one that comes from a module.
  template<typename T> using Formatted = std::conditional_t<FormatsAsText<std::decay_t<T>>, ::fmt::string_view, T &&>;

  template<typename T>
  // SAFETY: returns value or a view of it, and both are only used while value is alive.
  AU_UNSAFE [[nodiscard]] constexpr auto format_forward(T &&AU_IN(v) value) -> Formatted<T> AU_IN(v)
  {
    if constexpr (FormatsAsText<std::decay_t<T>>)
      return ::fmt::string_view(value.data(), value.size());
    else
      return std::forward<T>(value);
  }
#endif
} // namespace au::detail

export namespace au
{
  class Error;
}

export namespace au::containers
{
  template<memory::AllocatorHandle A = memory::HeapAllocator>
  struct AU_SEND("owns its characters", send) AU_SYNC("const functions only read", sync)
      AU_SORTABLE("compares bytes from the first to the last") BasicString
  {
    static constexpr usize npos = StringView::npos;

    static constexpr usize SSO_CAPACITY = sizeof(usize) * 3 - 1;

    using value_type = char;
    using size_type = usize;
    using difference_type = isize;
    using reference = char &;
    using const_reference = const char &;
    using pointer = char *;
    using const_pointer = const char *;
    using iterator = char *;
    using const_iterator = const char *;
    using reverse_iterator = std::reverse_iterator<iterator>;
    using const_reverse_iterator = std::reverse_iterator<const_iterator>;
    using allocator_type = A;

private:
    struct AU_TRUSTED("the string that has it frees the buffer") LongLayout
    {
      usize cap_flagged;
      usize size;
      char *ptr;
    };

    struct ShortLayout
    {
      u8 size_shifted;
      char data[SSO_CAPACITY + 1];
    };

    union AU_TRUSTED("is_short() says which layout is alive") Storage {
      LongLayout l;
      ShortLayout s;
    };

    Storage m_storage;

    AUXID_NO_UNIQUE_ADDRESS A m_allocator;

    // The validator tries functions out while it compiles (--inputs). Then, only the member that is alive can be read,
    // memory comes from std::allocator, and bytes cannot be copied without their type.
    [[nodiscard]] auto alloc_chars(usize count) -> char *
    {
#if !AUXID_FREESTANDING // Without the hosted library, there is no std::allocator.
      // SAFETY: the memory is not tied to the std::allocator.
      AU_UNSAFE if (AU_TRIED_OUT) return std::allocator<char>().allocate(count);
#endif
      // SAFETY: chars need no more than memory.
      AU_UNSAFE return static_cast<char *>(m_allocator.alloc(count, 1));
    }

    // SAFETY: only called with the buffer of the long layout, which alloc_chars() made with this size.
    AU_UNSAFE auto free_chars(char *p, usize count) -> void
    {
#if !AUXID_FREESTANDING
      if (AU_TRIED_OUT)
        return std::allocator<char>().deallocate(p, count);
#endif
      m_allocator.free(p, count, 1);
    }

    // Takes over what other has, and leaves it empty.
    // SAFETY: both layouts are trivially copyable. other is left empty and short, so one string owns the buffer.
    AU_UNSAFE auto take(Storage &other) noexcept -> void
    {
      if (!AU_TRIED_OUT)
        compiler::memcpy(&m_storage, &other, sizeof(m_storage));
      else if (AU_TRIED_OUT_ALIVE(other.s))
      {
        const usize size = static_cast<usize>(other.s.size_shifted >> 1);
        m_storage.s.size_shifted = other.s.size_shifted;
        for (usize i = 0; i <= size; ++i)
          m_storage.s.data[i] = other.s.data[i];
      }
      else
        m_storage.l = other.l;
      other.s.size_shifted = 0;
      other.s.data[0] = '\0';
    }

    [[nodiscard]] auto is_short() const -> bool
    {
      // SAFETY: the first byte overlaps the low byte of cap_flagged (little-endian), whose low bit is set only in the
      // long layout. Clang defines reading it through the other member. Only a function that is tried out cannot.
      AU_UNSAFE return AU_TRIED_OUT ? AU_TRIED_OUT_ALIVE(m_storage.s) : !(m_storage.s.size_shifted & 1);
    }

    [[nodiscard]] auto get_short_size() const -> usize
    {
      // SAFETY: only called in the short layout.
      AU_UNSAFE return static_cast<usize>(m_storage.s.size_shifted >> 1);
    }

    auto set_short_size(u8 size) -> void
    {
      // SAFETY: writing the byte makes the short layout the live one.
      AU_UNSAFE m_storage.s.size_shifted = static_cast<u8>(size << 1);
    }

    [[nodiscard]] auto get_data() -> char *
    {
      // SAFETY: is_short() says which layout is alive.
      AU_UNSAFE return is_short() ? m_storage.s.data : m_storage.l.ptr;
    }

    AU_NULL_TERMINATED [[nodiscard]] auto get_data() const -> const char *
    {
      // SAFETY: is_short() says which layout is alive.
      AU_UNSAFE return is_short() ? m_storage.s.data : m_storage.l.ptr;
    }

    [[nodiscard]] auto get_size() const -> usize
    {
      // SAFETY: is_short() says which layout is alive.
      AU_UNSAFE return is_short() ? get_short_size() : m_storage.l.size;
    }

    [[nodiscard]] auto get_capacity() const -> usize
    {
      // SAFETY: is_short() says which layout is alive.
      AU_UNSAFE return is_short() ? SSO_CAPACITY : (m_storage.l.cap_flagged >> 1);
    }

    auto set_long_capacity(usize cap) -> void
    {
      // SAFETY: writing the flag makes the long layout the live one; the callers also set its other members.
      AU_UNSAFE m_storage.l.cap_flagged = (cap << 1) | 1;
    }

    [[nodiscard]] static auto view_of(const char &AU_IN(a) c) -> StringView AU_IN(a)
    {
      // SAFETY: one char.
      AU_UNSAFE return StringView(&c, 1);
    }

    // Reserves, and returns `from` moved along with the buffer if it points into this string.
    // SAFETY: from points into this string's buffer, which holds get_size() chars and a terminator, or outside of it.
    // reserve keeps the contents, so the same char is at the same offset afterwards.
    AU_UNSAFE [[nodiscard]] auto reserve_keeping(usize new_cap, const char *from) -> const char *
    {
      const char *first = get_data();
      // std::less orders unrelated pointers too.
      const bool inside =
          !std::less<const char *>{}(from, first) && !std::less<const char *>{}(first + get_size(), from);
      if (!inside)
      {
        reserve(new_cap);
        return from;
      }
      const auto offset = static_cast<usize>(from - first);
      reserve(new_cap);
      return get_data() + offset;
    }

public:
    // SAFETY: starts the short layout, empty, before anything reads it.
    AU_UNSAFE BasicString()
      requires std::default_initializable<A>
    {
      m_storage.s.size_shifted = 0;
      m_storage.s.data[0] = '\0';
    }

    // SAFETY: starts the short layout, empty, before anything reads it.
    AU_UNSAFE explicit BasicString(A alloc) : m_allocator(std::move(alloc))
    {
      m_storage.s.size_shifted = 0;
      m_storage.s.data[0] = '\0';
    }

    // SAFETY: starts the short layout, empty, before anything reads it.
    AU_UNSAFE AU_IMPLICIT BasicString(AU_NULL_TERMINATED const char *str)
      requires std::default_initializable<A>
    {
      m_storage.s.size_shifted = 0;
      if (str)
        assign(StringView(str));
      else
        m_storage.s.data[0] = '\0';
    }

    // SAFETY: starts the short layout, empty, before anything reads it.
    AU_UNSAFE AU_NEEDS_TRUSTED("str points at len readable chars") BasicString(const char *str, usize len)
      requires std::default_initializable<A>
    {
      m_storage.s.size_shifted = 0;

      if (str != nullptr && len > 0)
      {
        assign(StringView(str, len));
      }
      else
      {
        m_storage.s.data[0] = '\0';
      }
    }

    // SAFETY: starts the short layout, empty, before anything reads it.
    AU_UNSAFE AU_IMPLICIT BasicString(StringView sv)
      requires std::default_initializable<A>
    {
      m_storage.s.size_shifted = 0;
      assign(sv);
    }

    // SAFETY: starts the short layout, empty, before anything reads it.
    AU_UNSAFE BasicString(StringView sv, A alloc) : m_allocator(std::move(alloc))
    {
      m_storage.s.size_shifted = 0;
      assign(sv);
    }

    // SAFETY: both layouts are trivially copyable. other is left empty and short, so one string owns the buffer.
    AU_UNSAFE BasicString(BasicString &&other) noexcept : m_allocator(static_cast<A &&>(other.m_allocator))
    {
      take(other.m_storage);
    }

    auto operator=(BasicString &&other) noexcept -> BasicString &
    {
      if (this != &other)
      {
        destroy();
        m_allocator = static_cast<A &&>(other.m_allocator);

        // SAFETY: the old buffer was released above.
        AU_UNSAFE take(other.m_storage);
      }
      return *this;
    }

    // SAFETY: starts the short layout, empty, before anything reads it.
    AU_UNSAFE BasicString(const BasicString &other) : m_allocator(other.m_allocator)
    {
      m_storage.s.size_shifted = 0;
      assign(StringView(other));
    }

    // Copies keep the source's allocator, as moves do: the copy constructor
    // takes it and copy assignment switches to it (releasing the old buffer
    // through the old allocator first). When both sides already share one
    // allocator the buffer is kept and reused.
    auto operator=(const BasicString &other) -> BasicString &
    {
      if (this != &other)
      {
        if (!memory::same_allocator(m_allocator, other.m_allocator))
        {
          destroy();
          // SAFETY: handles to one allocator may be copied, and free nothing themselves.
          AU_UNSAFE m_allocator = other.m_allocator;
        }
        assign(StringView(other));
      }
      return *this;
    }

    ~BasicString()
    {
      destroy();
    }

    [[nodiscard]] auto clone() const -> BasicString
    {
      // SAFETY: handles to one allocator may be copied, and free nothing themselves.
      AU_UNSAFE BasicString new_str(m_allocator);
      new_str.assign(StringView(*this));
      return new_str;
    }

    [[nodiscard]] auto get_allocator() const noexcept -> const A &
    {
      return m_allocator;
    }

    auto destroy() -> void
    {
      // SAFETY: the long layout is alive, and the buffer came from m_allocator with this size.
      AU_UNSAFE if (!is_short())
      {
        free_chars(m_storage.l.ptr, get_capacity() + 1);
      }
      // SAFETY: starts the short layout, empty.
      AU_UNSAFE
      {
        m_storage.s.size_shifted = 0;
        m_storage.s.data[0] = '\0';
      }
    }

    auto reserve(usize new_cap) -> void
    {
      usize current_cap = get_capacity();
      if (new_cap <= current_cap)
        return;
      if (new_cap > static_cast<usize>(-1) / 4)
        panic("String::reserve: too long");

      const usize new_alloc_size = new_cap + 1;

      // SAFETY: is_short() says which layout is alive. The new buffer is larger than the old one, so the contents
      // and their terminator fit; set_long_capacity comes after the other members of the long layout are set.
      AU_UNSAFE if (is_short())
      {
        char *new_mem = alloc_chars(new_alloc_size);

        usize current_len = get_short_size();
        if (current_len > 0)
        {
          compiler::memcpy(new_mem, m_storage.s.data, current_len);
        }
        new_mem[current_len] = '\0';

        m_storage.l.ptr = new_mem;
        m_storage.l.size = current_len;
        set_long_capacity(new_cap);
      }
      else
      {
        const usize old_alloc_size = current_cap + 1;

        void *expanded =
            AU_TRIED_OUT ? nullptr : m_allocator.realloc(m_storage.l.ptr, old_alloc_size, new_alloc_size, 1);

        if (expanded)
        {
          m_storage.l.ptr = (char *) expanded;
          set_long_capacity(new_cap);
        }
        else
        {
          char *new_mem = alloc_chars(new_alloc_size);

          usize current_len = m_storage.l.size;
          compiler::memcpy(new_mem, m_storage.l.ptr, current_len);
          new_mem[current_len] = '\0';

          free_chars(m_storage.l.ptr, old_alloc_size);

          m_storage.l.ptr = new_mem;
          set_long_capacity(new_cap);
        }
      }
    }

    // The functions that start with try_ return ErrorDomain::Memory if there is not enough memory, and the string is
    // unchanged then.

    // Makes room for new_cap chars in total. Until there are that many, appending needs no memory.
    [[nodiscard]] auto try_reserve(usize new_cap) -> ResultT<void, Error>
      requires memory::FallibleAllocator<A>;

    [[nodiscard]] auto try_append(StringView text) -> ResultT<void, Error>
      requires memory::FallibleAllocator<A>;

    [[nodiscard]] auto try_push_back(char c) -> ResultT<void, Error>
      requires memory::FallibleAllocator<A>;

    auto assign(StringView sv) -> void
    {
      usize len = sv.size();
      const char *from = sv.data();
      if (len > get_capacity())
      {
        // SAFETY: the same chars as before, wherever they are now.
        AU_UNSAFE from = reserve_keeping(len, from);
      }

      // SAFETY: the capacity is at least len, plus a terminator. sv may be a part of this string, so the
      // bytes may overlap.
      AU_UNSAFE if (is_short())
      {
        set_short_size(static_cast<u8>(len));
        if (len > 0)
          compiler::memmove(m_storage.s.data, from, len);
        m_storage.s.data[len] = '\0';
      }
      else
      {
        if (len > 0)
          compiler::memmove(m_storage.l.ptr, from, len);
        m_storage.l.ptr[len] = '\0';
        m_storage.l.size = len;
      }
    }

    auto append(StringView sv) -> void
    {
      if (sv.empty())
        return;

      usize cur_len = size();
      usize req_len = cur_len + sv.size();
      const char *from = sv.data();

      if (req_len > get_capacity())
      {
        usize next_cap = get_capacity() * 2;
        if (next_cap < req_len)
          next_cap = req_len;
        // SAFETY: the same chars as before, wherever they are now.
        AU_UNSAFE from = reserve_keeping(next_cap, from);
      }

      // SAFETY: the capacity is at least req_len, plus a terminator. sv may be a part of this string that ends with the
      // terminator, so the bytes may overlap.
      AU_UNSAFE compiler::memmove(get_data() + cur_len, from, sv.size());

      // SAFETY: as above.
      AU_UNSAFE if (is_short())
      {
        set_short_size(static_cast<u8>(req_len));
        m_storage.s.data[req_len] = '\0';
      }
      else
      {
        m_storage.l.size = req_len;
        m_storage.l.ptr[req_len] = '\0';
      }
    }

public:
    AU_NULL_TERMINATED [[nodiscard]] auto c_str() const -> const char *
    {
      return get_data();
    }

    AU_NULL_TERMINATED [[nodiscard]] auto data() const -> const char *
    {
      return get_data();
    }

    [[nodiscard]] auto data() -> char *
    {
      return get_data();
    }

    [[nodiscard]] auto size() const -> usize
    {
      return get_size();
    }

    [[nodiscard]] auto length() const -> usize
    {
      return get_size();
    }

    [[nodiscard]] auto empty() const -> bool
    {
      return get_size() == 0;
    }

public:
    auto push(char c) -> void
    {
      char tmp = c;
      // SAFETY: one char.
      AU_UNSAFE append(StringView(&tmp, 1));
    }

    auto pop() -> void
    {
      const usize current_size = get_size();

      if (current_size > 0)
      {
        const usize new_size = current_size - 1;

        // SAFETY: is_short() says which layout is alive, and new_size is below the size.
        AU_UNSAFE if (is_short())
        {
          m_storage.s.data[new_size] = '\0';
          set_short_size(static_cast<u8>(new_size));
        }
        else
        {
          m_storage.l.ptr[new_size] = '\0';
          m_storage.l.size = new_size;
        }
      }
    }

    auto push_back(char c) -> void
    {
      usize cur_len = get_size();
      if (cur_len >= get_capacity())
      {
        reserve(cur_len == 0 ? 8 : get_capacity() * 2);
      }

      // SAFETY: is_short() says which layout is alive; the capacity is above cur_len, plus a terminator.
      AU_UNSAFE if (is_short())
      {
        m_storage.s.data[cur_len] = c;
        m_storage.s.data[cur_len + 1] = '\0';
        set_short_size(static_cast<u8>(cur_len + 1));
      }
      else
      {
        m_storage.l.ptr[cur_len] = c;
        m_storage.l.ptr[cur_len + 1] = '\0';
        m_storage.l.size = cur_len + 1;
      }
    }

    auto pop_back() -> void
    {
      pop();
    }

public:
    auto begin() -> char *
    {
      return get_data();
    }

    auto end() -> char *
    {
      // SAFETY: the buffer holds get_size() chars and a terminator.
      AU_UNSAFE return get_data() + get_size();
    }

    [[nodiscard]] auto begin() const -> const char *
    {
      return get_data();
    }

    [[nodiscard]] auto end() const -> const char *
    {
      // SAFETY: the buffer holds get_size() chars and a terminator.
      AU_UNSAFE return get_data() + get_size();
    }

    [[nodiscard]] auto cbegin() const noexcept -> const_iterator
    {
      return begin();
    }

    [[nodiscard]] auto cend() const noexcept -> const_iterator
    {
      return end();
    }

    // SAFETY: only wraps the iterator.
    AU_UNSAFE [[nodiscard]] auto rbegin() noexcept -> reverse_iterator
    {
      return reverse_iterator(end());
    }

    // SAFETY: only wraps the iterator.
    AU_UNSAFE [[nodiscard]] auto rend() noexcept -> reverse_iterator
    {
      return reverse_iterator(begin());
    }

    // SAFETY: only wraps the iterator.
    AU_UNSAFE [[nodiscard]] auto rbegin() const noexcept -> const_reverse_iterator
    {
      return const_reverse_iterator(end());
    }

    // SAFETY: only wraps the iterator.
    AU_UNSAFE [[nodiscard]] auto rend() const noexcept -> const_reverse_iterator
    {
      return const_reverse_iterator(begin());
    }

    // SAFETY: only wraps the iterator.
    AU_UNSAFE [[nodiscard]] auto crbegin() const noexcept -> const_reverse_iterator
    {
      return rbegin();
    }

    // SAFETY: only wraps the iterator.
    AU_UNSAFE [[nodiscard]] auto crend() const noexcept -> const_reverse_iterator
    {
      return rend();
    }

    [[nodiscard]] auto back() -> char &
    {
      if AU_UNLIKELY (get_size() == 0)
        panic("Called back() on empty String");
      // SAFETY: not empty, as checked above.
      AU_UNSAFE return get_data()[get_size() - 1];
    }

    [[nodiscard]] auto back() const -> const char &
    {
      if AU_UNLIKELY (get_size() == 0)
        panic("Called back() on empty String");
      // SAFETY: not empty, as checked above.
      AU_UNSAFE return get_data()[get_size() - 1];
    }

    AU_IMPLICIT operator Span<char>()
    {
      // SAFETY: the buffer holds get_size() chars.
      AU_UNSAFE return Span<char>(get_data(), get_size());
    }

    AU_IMPLICIT operator Span<const char>() const
    {
      // SAFETY: the buffer holds get_size() chars.
      AU_UNSAFE return Span<const char>(get_data(), get_size());
    }

    AU_IMPLICIT operator StringView() const
    {
      // SAFETY: the buffer holds get_size() chars.
      AU_UNSAFE return StringView(get_data(), get_size());
    }

    [[nodiscard]] auto as_bytes() const -> Span<const u8>
    {
      // SAFETY: the buffer holds get_size() chars, and u8 is unsigned char, which may read any object's bytes.
      AU_UNSAFE return Span<const u8>(reinterpret_cast<const u8 *>(get_data()), get_size());
    }

    [[nodiscard]] auto find(char c, usize pos = 0) const -> usize
    {
      return StringView(*this).find(c, pos);
    }

    [[nodiscard]] auto find(StringView v, usize pos = 0) const -> usize
    {
      return StringView(*this).find(v, pos);
    }

    [[nodiscard]] auto find(AU_NULL_TERMINATED const char *s, usize pos = 0) const -> usize
    {
      return StringView(*this).find(StringView(s), pos);
    }

    [[nodiscard]] auto find_first_of(StringView set, usize pos = 0) const -> usize
    {
      return StringView(*this).find_first_of(set, pos);
    }

    [[nodiscard]] auto find_first_not_of(StringView set, usize pos = 0) const -> usize
    {
      return StringView(*this).find_first_not_of(set, pos);
    }

    [[nodiscard]] auto find_last_of(StringView set, usize pos = npos) const -> usize
    {
      return StringView(*this).find_last_of(set, pos);
    }

    [[nodiscard]] auto find_last_not_of(StringView set, usize pos = npos) const -> usize
    {
      return StringView(*this).find_last_not_of(set, pos);
    }

    [[nodiscard]] auto starts_with(StringView prefix) const -> bool
    {
      return StringView(*this).starts_with(prefix);
    }

    [[nodiscard]] auto ends_with(StringView suffix) const -> bool
    {
      return StringView(*this).ends_with(suffix);
    }

    [[nodiscard]] auto contains(char c) const -> bool
    {
      return StringView(*this).contains(c);
    }

    [[nodiscard]] auto contains(StringView v) const -> bool
    {
      return StringView(*this).contains(v);
    }

    auto operator+=(StringView other) -> void
    {
      append(other);
    }

public:
    auto clear() -> void
    {
      // SAFETY: is_short() says which layout is alive.
      AU_UNSAFE if (is_short()) set_short_size(0);
      else m_storage.l.size = 0;

      // SAFETY: the buffer always holds at least a terminator.
      AU_UNSAFE get_data()[0] = '\0';
    }

    [[nodiscard]] auto substr(usize pos, usize count = npos) const -> StringView AU_IN(self)
    {
      return StringView(*this).substr(pos, count);
    }

    // The part without leading and trailing chars from set (by default ASCII whitespace).
    [[nodiscard]] auto trim(StringView set = " \t\n\v\f\r") const -> StringView AU_IN(self)
    {
      return StringView(*this).trim(set);
    }

    // These four give views into this text, as those of StringView do.
    [[nodiscard]] auto split(StringView AU_IN(self) separator) const -> SplitView AU_IN(self)
    {
      return StringView(*this).split(separator);
    }

    [[nodiscard]] auto split_at_any_of(StringView AU_IN(self) separators) const -> SplitView AU_IN(self)
    {
      return StringView(*this).split_at_any_of(separators);
    }

    [[nodiscard]] auto split_whitespace() const -> SplitView
    {
      return StringView(*this).split_whitespace();
    }

    [[nodiscard]] auto lines() const -> SplitView
    {
      return StringView(*this).lines();
    }

    // Formatting uses the vendored {fmt}, in both libraries: fmt's format syntax, and a type of
    // your own needs an fmt::formatter (include <auxid/format.hpp>).
private:
    // Output iterator appending straight into a BasicString, so vformat never
    // routes through a std::string temporary on the global heap.
    struct AU_TRUSTED("only vformat() makes one, for a string that outlives it") AppendIterator
    {
      using iterator_category = std::output_iterator_tag;
      using value_type = void;
      using difference_type = isize;
      using pointer = void;
      using reference = void;

      BasicString *target = nullptr;

      constexpr auto operator*() -> AppendIterator &
      {
        return *this;
      }

      constexpr auto operator++() -> AppendIterator &
      {
        return *this;
      }

      constexpr auto operator++(int) -> AppendIterator
      {
        return *this;
      }

      auto operator=(char c) -> AppendIterator &
      {
        // SAFETY: the string outlives its iterators.
        AU_UNSAFE target->append(StringView(&c, 1));
        return *this;
      }
    };

public:
#if AUXID_FREESTANDING && !AUXID_HAS_FP_REGISTERS
    // Declared so that a call explains itself.
    template<typename... Args>
    static auto format(StringView, const Args &...) -> BasicString
      requires std::default_initializable<A>
    {
      static_assert(sizeof...(Args) < 0,
                    "String::format needs floating-point registers: fmt's argument handling passes doubles in "
                    "them, and this target is compiled without (-mno-sse, -mgeneral-regs-only). See "
                    "docs/FREESTANDING.md.");
      return {};
    }
#else
    // fmt is a runtime format string: an invalid one, or an argument that doesn't fit it, panics
    // in libauxid-core and reports and aborts in libauxid. Treat runtime format strings as
    // trusted.
    // SAFETY: fmt checks args against the format string while it runs, and out outlives the iterator.
    AU_UNSAFE static auto vformat(StringView fmt, ::fmt::format_args args) -> BasicString
      requires std::default_initializable<A>
    {
      BasicString out;
      ::fmt::vformat_to(AppendIterator{&out}, ::fmt::string_view{fmt.data(), fmt.size()}, args);
      return out;
    }

    template<typename... Args>
    // SAFETY: converted holds copies or views of args, which outlive this call.
    AU_UNSAFE static auto format(StringView fmt, AU_NULL_TERMINATED const Args &...args) -> BasicString
      requires std::default_initializable<A>
    {
      auto converted = std::make_tuple(::au::detail::format_forward(args)...);
      return std::apply([&](auto &...conv) { return vformat(fmt, ::fmt::make_format_args(conv...)); }, converted);
    }
#endif
  };

  using String = BasicString<memory::HeapAllocator>;
} // namespace au::containers

export namespace au
{
  constexpr auto operator==(StringView lhs, AU_NULL_TERMINATED const char *rhs) -> bool
  {
    return lhs == StringView(rhs);
  }

  constexpr auto operator==(AU_NULL_TERMINATED const char *lhs, StringView rhs) -> bool
  {
    return StringView(lhs) == rhs;
  }
} // namespace au

export namespace au::containers
{
  template<class A1, class A2> inline auto operator==(const BasicString<A1> &lhs, const BasicString<A2> &rhs) -> bool
  {
    if constexpr (std::is_same_v<A1, A2>)
    {
      if (&lhs == &rhs)
        return true;
    }
    if (lhs.size() != rhs.size())
      return false;
    return StringView(lhs) == StringView(rhs);
  }

  template<class A> inline auto operator==(const BasicString<A> &lhs, StringView rhs) -> bool
  {
    return StringView(lhs) == rhs;
  }

  template<class A> inline auto operator==(StringView lhs, const BasicString<A> &rhs) -> bool
  {
    return lhs == StringView(rhs);
  }

  template<class A> inline auto operator==(const BasicString<A> &lhs, AU_NULL_TERMINATED const char *rhs) -> bool
  {
    return StringView(lhs) == StringView(rhs);
  }

  template<class A> inline auto operator==(AU_NULL_TERMINATED const char *lhs, const BasicString<A> &rhs) -> bool
  {
    return StringView(lhs) == StringView(rhs);
  }

  template<class A1, class A2>
  inline auto operator<=>(const BasicString<A1> &lhs, const BasicString<A2> &rhs) -> std::strong_ordering
  {
    return StringView(lhs) <=> StringView(rhs);
  }

  template<class A> inline auto operator<=>(const BasicString<A> &lhs, StringView rhs) -> std::strong_ordering
  {
    return StringView(lhs) <=> rhs;
  }

  template<class A>
  inline auto operator<=>(const BasicString<A> &lhs, AU_NULL_TERMINATED const char *rhs) -> std::strong_ordering
  {
    return StringView(lhs) <=> StringView(rhs);
  }

  template<class A> inline auto operator+(const BasicString<A> &lhs, StringView rhs) -> BasicString<A>
  {
    BasicString<A> result(lhs.get_allocator());
    result.reserve(lhs.size() + rhs.size());
    result.append(lhs);
    result.append(rhs);
    return result;
  }

  template<class A> inline auto operator+(StringView lhs, const BasicString<A> &rhs) -> BasicString<A>
  {
    BasicString<A> result(rhs.get_allocator());
    result.reserve(lhs.size() + rhs.size());
    result.append(lhs);
    result.append(rhs);
    return result;
  }

  template<class A> inline auto operator+(const BasicString<A> &lhs, const BasicString<A> &rhs) -> BasicString<A>
  {
    BasicString<A> result(lhs.get_allocator());
    result.reserve(lhs.size() + rhs.size());
    result.append(lhs);
    result.append(rhs);
    return result;
  }

  template<class A>
  inline auto operator+(AU_NULL_TERMINATED const char *lhs, const BasicString<A> &rhs) -> BasicString<A>
  {
    return StringView(lhs) + rhs;
  }

  template<class A>
  inline auto operator+(const BasicString<A> &lhs, AU_NULL_TERMINATED const char *rhs) -> BasicString<A>
  {
    return lhs + StringView(rhs);
  }

  template<class A> inline auto operator+(const BasicString<A> &lhs, char rhs) -> BasicString<A>
  {
    BasicString<A> result(lhs.get_allocator());
    result.reserve(lhs.size() + 1);
    result.append(lhs);
    result.push(rhs);
    return result;
  }
} // namespace au::containers

export namespace au
{
  template<memory::AllocatorHandle A> using BasicString = containers::BasicString<A>;
  using String = containers::String;
} // namespace au

export namespace au::containers
{
  struct NullOptType
  {
    explicit constexpr NullOptType(int)
    {
    }
  };

  inline constexpr NullOptType nullopt{0};

  template<typename T>
  class [[nodiscard]] AU_SEND("owns its value", send) AU_SYNC("const functions only read", sync) Option
  {
    static_assert(!std::is_reference_v<T>, "Option<T&> is not allowed. Use Option<T*>.");

    union AU_TRUSTED("m_has_value says which one is alive") {
      char m_dummy;
      T m_val;
    };

    bool m_has_value;

public:
    constexpr Option() noexcept : m_dummy(0), m_has_value(false)
    {
    }

    AU_IMPLICIT constexpr Option(NullOptType) noexcept : m_dummy(0), m_has_value(false)
    {
    }

    AU_IMPLICIT constexpr Option(const T &val) : m_val(val), m_has_value(true)
    {
    }

    AU_IMPLICIT constexpr Option(T &&val) : m_val(std::move(val)), m_has_value(true)
    {
    }

    AU_IMPLICIT constexpr Option(const std::optional<T> &opt) : m_dummy(0), m_has_value(false)
    {
      if (opt.has_value())
      {
        // SAFETY: no value is alive yet; m_has_value is set right after.
        AU_UNSAFE au::construct_at(&m_val, *opt);
        m_has_value = true;
      }
    }

    AU_IMPLICIT constexpr Option(std::optional<T> &&opt) : m_dummy(0), m_has_value(false)
    {
      if (opt.has_value())
      {
        // SAFETY: no value is alive yet; m_has_value is set right after.
        AU_UNSAFE au::construct_at(&m_val, std::move(*opt));
        m_has_value = true;
      }
    }

    AU_IMPLICIT [[nodiscard]] constexpr operator std::optional<T>() const &
    {
      // SAFETY: m_has_value says whether m_val is alive.
      AU_UNSAFE if (m_has_value) return std::optional<T>{m_val};
      return std::nullopt;
    }

    AU_IMPLICIT [[nodiscard]] constexpr operator std::optional<T>() &&
    {
      // SAFETY: m_has_value says whether m_val is alive.
      AU_UNSAFE if (m_has_value) return std::optional<T>{std::move(m_val)};
      return std::nullopt;
    }

    constexpr Option(const Option &other) : m_dummy(0), m_has_value(false)
    {
      if (other.m_has_value)
      {
        // SAFETY: other holds a value, and none is alive here yet.
        AU_UNSAFE au::construct_at(&m_val, other.m_val);
        m_has_value = true;
      }
    }

    constexpr Option(Option &&other) noexcept : m_dummy(0), m_has_value(false)
    {
      if (other.m_has_value)
      {
        // SAFETY: other holds a value, and none is alive here yet.
        AU_UNSAFE au::construct_at(&m_val, std::move(other.m_val));
        m_has_value = true;
      }
    }

    constexpr ~Option()
      requires(!std::is_trivially_destructible_v<T>)
    {
      reset();
    }

    constexpr ~Option() = default;

public:
    auto operator=(NullOptType) -> Option &
    {
      reset();
      return *this;
    }

    auto operator=(const Option &other) -> Option &
    {
      if (this != &other)
      {
        // SAFETY: each m_has_value says whether that value is alive.
        AU_UNSAFE if (other.m_has_value)
        {
          if (m_has_value)
          {
            m_val = other.m_val;
          }
          else
          {
            au::construct_at(&m_val, other.m_val);
            m_has_value = true;
          }
        }
        else
        {
          reset();
        }
      }
      return *this;
    }

    auto operator=(Option &&other) noexcept -> Option &
    {
      if (this != &other)
      {
        // SAFETY: each m_has_value says whether that value is alive.
        AU_UNSAFE if (other.m_has_value)
        {
          if (m_has_value)
          {
            m_val = std::move(other.m_val);
          }
          else
          {
            au::construct_at(&m_val, std::move(other.m_val));
            m_has_value = true;
          }
        }
        else
        {
          reset();
        }
      }
      return *this;
    }

public:
    [[nodiscard]] constexpr auto has_value() const -> bool
    {
      return m_has_value;
    }

    [[nodiscard]] constexpr auto is_some() const -> bool
    {
      return m_has_value;
    }

    [[nodiscard]] constexpr auto is_none() const -> bool
    {
      return !m_has_value;
    }

    constexpr explicit operator bool() const
    {
      return m_has_value;
    }

    constexpr auto operator*() & -> T &
    {
      if (!m_has_value)
        panic("Option::operator* on None");
      // SAFETY: checked above.
      AU_UNSAFE return m_val;
    }

    constexpr auto operator*() const & -> const T &
    {
      if (!m_has_value)
        panic("Option::operator* on None");
      // SAFETY: checked above.
      AU_UNSAFE return m_val;
    }

    constexpr auto operator->() -> T *
    {
      if (!m_has_value)
        panic("Option::operator-> on None");
      // SAFETY: checked above.
      AU_UNSAFE return &m_val;
    }

    constexpr auto operator->() const -> const T *
    {
      if (!m_has_value)
        panic("Option::operator-> on None");
      // SAFETY: checked above.
      AU_UNSAFE return &m_val;
    }

    constexpr auto unwrap(std::source_location loc = std::source_location::current()) & -> T &
    {
      if (!m_has_value)
        panic("Called unwrap() on None Option", loc);
      // SAFETY: checked above.
      AU_UNSAFE return m_val;
    }

    constexpr auto unwrap(std::source_location loc = std::source_location::current()) const & -> const T &
    {
      if (!m_has_value)
        panic("Called unwrap() on None Option", loc);
      // SAFETY: checked above.
      AU_UNSAFE return m_val;
    }

    constexpr auto unwrap(std::source_location loc = std::source_location::current()) && -> T
    {
      if (!m_has_value)
        panic("Called unwrap() on None Option", loc);
      // SAFETY: checked above.
      AU_UNSAFE return std::move(m_val);
    }

    constexpr auto expect(AU_NULL_TERMINATED const char *msg,
                          std::source_location loc = std::source_location::current()) & -> T &
    {
      if (!m_has_value)
        panic(msg, loc);
      // SAFETY: checked above.
      AU_UNSAFE return m_val;
    }

    template<typename U> constexpr auto value_or(U &&def) const & -> T
    {
      // SAFETY: m_has_value says whether m_val is alive.
      AU_UNSAFE return m_has_value ? m_val : static_cast<T>(std::forward<U>(def));
    }

    template<typename U> constexpr auto value_or(U &&def) && -> T
    {
      // SAFETY: m_has_value says whether m_val is alive.
      AU_UNSAFE return m_has_value ? std::move(m_val) : static_cast<T>(std::forward<U>(def));
    }

    template<typename F> constexpr auto map(F &&f) const & -> Option<std::invoke_result_t<F, const T &>>
    {
      if (m_has_value)
      {
        // SAFETY: checked above.
        AU_UNSAFE return std::invoke(std::forward<F>(f), m_val);
      }
      return nullopt;
    }

public:
    auto reset() -> void
    {
      if (m_has_value)
      {
        if constexpr (!std::is_trivially_destructible_v<T>)
        {
          // SAFETY: checked above; m_has_value is cleared below.
          AU_UNSAFE au::destroy_at(&m_val);
        }
        m_has_value = false;
      }
    }
  };
} // namespace au::containers

export namespace au::containers
{
  // What a container lends: a reference that fits into an Option. Strict code may not follow the pointer that find()
  // returns, because nothing says that it was checked. It may use this:
  //
  //   if (const auto name = names.get(id))
  //     print(name->get());
  template<typename T> class AU_LIFETIME(a) Ref
  {
public:
    explicit constexpr Ref(const T &AU_IN(a) value) : m_value(value)
    {
    }

    [[nodiscard]] constexpr auto get() const -> const T &AU_IN(a)
    {
      return m_value;
    }

private:
    const T &AU_IN(a) m_value;
  };

  // The same for something that can be changed.
  template<typename T> class AU_LIFETIME(a) MutRef
  {
public:
    explicit constexpr MutRef(T &AU_IN(a) value) : m_value(value)
    {
    }

    [[nodiscard]] constexpr auto get() -> T &
    {
      return m_value;
    }

private:
    T &AU_IN(a) m_value;
  };
} // namespace au::containers

export namespace au
{
  template<typename T> using Option = containers::Option<T>;
  using containers::nullopt;
  template<typename T> using Ref = containers::Ref<T>;
  template<typename T> using MutRef = containers::MutRef<T>;
} // namespace au

#if !AUXID_FREESTANDING
namespace au::containers::detail
{
  // What a case of match() takes and returns. Only for decltype.
  template<typename C, typename R, typename P> auto param_of(auto (C::*)(P)->R) -> std::type_identity<P>;
  template<typename C, typename R, typename P> auto param_of(auto (C::*)(P) const->R) -> std::type_identity<P>;
  template<typename C, typename R, typename P> auto result_of(auto (C::*)(P)->R) -> std::type_identity<R>;
  template<typename C, typename R, typename P> auto result_of(auto (C::*)(P) const->R) -> std::type_identity<R>;

  // A lambda with one parameter, whose type is written out.
  template<typename F>
  concept Case = requires { param_of(&std::remove_cvref_t<F>::operator()); };

  template<Case F> using ParamOf = decltype(param_of(&std::remove_cvref_t<F>::operator()))::type;
  template<Case F> using ResultOf = decltype(result_of(&std::remove_cvref_t<F>::operator()))::type;
  template<Case F, typename T> inline constexpr bool is_case_for = std::is_same_v<std::remove_cvref_t<ParamOf<F>>, T>;

  template<typename T, typename... F> inline constexpr usize cases_for = (usize{is_case_for<F, T>} + ... + 0);

  template<typename T, typename R, typename V, typename F, typename... Rest>
  auto call_case(V &AU_IN(a) value, F &first, Rest &...rest) -> R AU_IN(a)
  {
    if constexpr (is_case_for<F, T>)
      return first(value);
    else
      return call_case<T, R>(value, rest...);
  }

  template<usize I, typename R, typename V, typename... F>
  auto match_from(V &AU_IN(a) variant, F &...cases) -> R AU_IN(a)
  {
    if constexpr (I + 1 < std::variant_size_v<std::remove_const_t<V>>)
      if (variant.index() != I)
        return match_from<I + 1, R>(variant, cases...);
    return call_case<std::variant_alternative_t<I, std::remove_const_t<V>>, R>(std::get<I>(variant), cases...);
  }
} // namespace au::containers::detail

export namespace au
{
  // std::variant, without including <variant>. With libstdc++ 14, Clang 21 cannot use that header and this module in one
  // file.
  template<typename... T> using Variant = std::variant<T...>;

  // Calls the case for what a variant holds now:
  //
  //   const f32 area = match(shape, [](const Circle &c) -> f32 { return c.radius * c.radius * PI; },
  //                                 [](const Rect &r) -> f32 { return r.width * r.height; });
  //
  // Each type of the variant needs exactly one case, which names that type. So a type that is added later does not
  // compile until it is handled, and no case gets a value that was converted.
  template<typename... T, containers::detail::Case First, containers::detail::Case... F>
  auto match(const std::variant<T...> &AU_IN(a) variant, First &&first, F &&...cases)
      -> containers::detail::ResultOf<First> AU_IN(a)
  {
    static_assert(((containers::detail::cases_for<T, First, F...> == 1) && ...),
                  "match() needs exactly one case for every type of the variant.");
    static_assert(1 + sizeof...(F) == sizeof...(T), "match() has a case for a type that this variant does not have.");
    static_assert((std::is_same_v<containers::detail::ResultOf<First>, containers::detail::ResultOf<F>> && ...),
                  "All cases of match() have to return the same type. Write it out, as in [](int x) -> i64 {...}.");
    if (variant.valueless_by_exception())
      panic("match() on a variant without a value");
    return containers::detail::match_from<0, containers::detail::ResultOf<First>>(variant, first, cases...);
  }

  // The same for cases that change what the variant holds.
  template<typename... T, containers::detail::Case First, containers::detail::Case... F>
  auto match(std::variant<T...> &AU_IN(a) variant, First &&first, F &&...cases)
      -> containers::detail::ResultOf<First> AU_IN(a)
  {
    static_assert(((containers::detail::cases_for<T, First, F...> == 1) && ...),
                  "match() needs exactly one case for every type of the variant.");
    static_assert(1 + sizeof...(F) == sizeof...(T), "match() has a case for a type that this variant does not have.");
    static_assert((std::is_same_v<containers::detail::ResultOf<First>, containers::detail::ResultOf<F>> && ...),
                  "All cases of match() have to return the same type. Write it out, as in [](int x) -> i64 {...}.");
    if (variant.valueless_by_exception())
      panic("match() on a variant without a value");
    return containers::detail::match_from<0, containers::detail::ResultOf<First>>(variant, first, cases...);
  }
} // namespace au
#endif

export namespace au
{
  // Two different elements at once, to change one with the help of the other. Two borrows of elements look like two
  // borrows of the whole container to Strict. This checks that they differ, and stops the program if not:
  //
  //   with_two_elements(accounts, from, to, [&](Account &a, Account &b) { ... });
  template<std::ranges::contiguous_range C, typename F>
  auto with_two_elements(C &container, usize i, usize j, F &&f) -> void
  {
    const Span all(container);
    if (i == j)
      panic("with_two_elements() needs two different elements");
    if (i >= all.size() || j >= all.size())
      panic("with_two_elements() of an element that is not there");
    // SAFETY: two elements of one container, and checked to be different ones.
    AU_UNSAFE f(all[i], all[j]);
  }

  // The first `count` elements and the rest, as two spans that may both be changed, also by two threads.
  template<std::ranges::contiguous_range C, typename F> auto with_split_at(C &container, usize count, F &&f) -> void
  {
    const Span all(container);
    if (count > all.size())
      panic("with_split_at() behind the end");
    // SAFETY: the two do not overlap.
    AU_UNSAFE f(all.first(count), all.subspan(count));
  }
} // namespace au

// ASCII character classes and case folding, for parsing protocols, firmware tables, command
// lines and config text. Bytes above 0x7f belong to no class and have no case, so UTF-8 text
// passes through unchanged. Independent of any locale.
export namespace au::ascii
{
  [[nodiscard]] constexpr auto is_digit(char c) -> bool
  {
    return c >= '0' && c <= '9';
  }

  [[nodiscard]] constexpr auto is_upper(char c) -> bool
  {
    return c >= 'A' && c <= 'Z';
  }

  [[nodiscard]] constexpr auto is_lower(char c) -> bool
  {
    return c >= 'a' && c <= 'z';
  }

  [[nodiscard]] constexpr auto is_alpha(char c) -> bool
  {
    return is_upper(c) || is_lower(c);
  }

  [[nodiscard]] constexpr auto is_alnum(char c) -> bool
  {
    return is_alpha(c) || is_digit(c);
  }

  [[nodiscard]] constexpr auto is_xdigit(char c) -> bool
  {
    return is_digit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
  }

  // Space, \t, \n, \v, \f and \r.
  [[nodiscard]] constexpr auto is_space(char c) -> bool
  {
    return c == ' ' || (c >= '\t' && c <= '\r');
  }

  [[nodiscard]] constexpr auto is_cntrl(char c) -> bool
  {
    return (c >= 0 && c < 0x20) || c == 0x7f;
  }

  // Visible characters and space.
  [[nodiscard]] constexpr auto is_print(char c) -> bool
  {
    return c >= 0x20 && c < 0x7f;
  }

  // Visible characters.
  [[nodiscard]] constexpr auto is_graph(char c) -> bool
  {
    return c > 0x20 && c < 0x7f;
  }

  [[nodiscard]] constexpr auto is_punct(char c) -> bool
  {
    return is_graph(c) && !is_alnum(c);
  }

  [[nodiscard]] constexpr auto to_lower(char c) -> char
  {
    return is_upper(c) ? static_cast<char>(c + ('a' - 'A')) : c;
  }

  [[nodiscard]] constexpr auto to_upper(char c) -> char
  {
    return is_lower(c) ? static_cast<char>(c - ('a' - 'A')) : c;
  }

  // The value of c as a digit in bases up to 36 (0-9, then a-z in either case), or None.
  [[nodiscard]] constexpr auto digit_value(char c) -> Option<u8>
  {
    if (is_digit(c))
      return static_cast<u8>(c - '0');
    if (is_alpha(c))
      return static_cast<u8>(to_lower(c) - 'a' + 10);
    return containers::nullopt;
  }

  // Orders a and b like a byte-wise compare of their lower-case forms: negative, zero or positive.
  [[nodiscard]] constexpr auto compare_ignore_case(StringView a, StringView b) -> int
  {
    const usize n = a.size() < b.size() ? a.size() : b.size();
    for (usize i = 0; i < n; ++i)
    {
      const auto x = static_cast<unsigned char>(to_lower(a[i]));
      const auto y = static_cast<unsigned char>(to_lower(b[i]));
      if (x != y)
        return x < y ? -1 : 1;
    }
    if (a.size() == b.size())
      return 0;
    return a.size() < b.size() ? -1 : 1;
  }

  [[nodiscard]] constexpr auto equal_ignore_case(StringView a, StringView b) -> bool
  {
    return a.size() == b.size() && compare_ignore_case(a, b) == 0;
  }

  [[nodiscard]] constexpr auto starts_with_ignore_case(StringView text, StringView prefix) -> bool
  {
    return prefix.size() <= text.size() && compare_ignore_case(text.substr(0, prefix.size()), prefix) == 0;
  }

  [[nodiscard]] constexpr auto ends_with_ignore_case(StringView text, StringView suffix) -> bool
  {
    if (suffix.size() > text.size())
      return false;
    // SAFETY: suffix.size() <= text.size() was checked above.
    AU_UNSAFE return compare_ignore_case(StringView(text.data() + text.size() - suffix.size(), suffix.size()),
                                         suffix) == 0;
  }

  // Where needle first occurs in text at or after pos, ignoring case, or StringView::npos. An
  // empty needle is found at pos.
  [[nodiscard]] constexpr auto find_ignore_case(StringView text, StringView needle, usize pos = 0) -> usize
  {
    if (pos > text.size() || needle.size() > text.size() - pos)
      return StringView::npos;
    for (usize at = pos; at + needle.size() <= text.size(); ++at)
    {
      usize i = 0;
      while (i < needle.size() && to_lower(text[at + i]) == to_lower(needle[i]))
        ++i;
      if (i == needle.size())
        return at;
    }
    return StringView::npos;
  }
} // namespace au::ascii

export namespace au
{
  // The Auxid error currency (DECISIONS.md D-008). Small, movable, and
  // allocation-free unless a message is attached: an Err(Error::os_last())
  // costs no more than returning an int. The OS Foundation Layer's honest
  // error unit is the raw platform code plus a domain tag (D-002) — a
  // classifier (e.g. fs_kind()) can be layered on later without changing
  // this type.
  enum class ErrorDomain : u16
  {
    Generic, // unclassified failures, incl. bare fail("...")
    Os,      // raw errno / GetLastError from the OS Foundation Layer
    Fs,      // filesystem ops; code is the platform error value
    Net,     // reserved for IANet interop
    Parse,
    App,        // product-defined codes
    Memory,     // there is not enough memory
    Arithmetic, // a result does not fit in its type, or a division by zero
    Status,     // code is an au::Status
  };

  // What went wrong, as a number that means the same in every package. A C API returns the same numbers, so a number
  // never changes, and new ones can come: treat this list as open. 100 and above belong to single packages, and
  // docs/C-API.md says which.
  enum class Status : i32
  {
    Ok = 0,
    InvalidArgument = 1,  // the caller passed something wrong
    OutOfMemory = 2,      // there is not enough memory
    IoError = 3,          // reading, writing or a device failed
    Unsupported = 4,      // it is right, but cannot be done here
    ParseError = 5,       // the input is malformed
    LimitExceeded = 6,    // more than a limit allows, or than a type can hold
    ValidationFailed = 7, // it could be read, but breaks a rule
    Cancelled = 8,        // the caller asked to stop
    Internal = 9,         // a bug in the library
    NotFound = 10,        // there is no such file, device or name
    Timeout = 11,         // the time was over
    Closed = 12,          // the other side is gone, or the device was pulled out
    PermissionDenied = 13,
    AlreadyExists = 14,
    InvalidState = 15, // right in itself, but not at this moment
    Failed = 16,       // something else, and the text says what
  };

  // Such as "not_found", for logs and for a C API. "unknown" for a number that is not in the list.
  AU_NULL_TERMINATED [[nodiscard]] constexpr auto status_name(Status status) -> const char *
  {
    switch (status)
    {
    case Status::Ok:
      return "ok";
    case Status::InvalidArgument:
      return "invalid_argument";
    case Status::OutOfMemory:
      return "out_of_memory";
    case Status::IoError:
      return "io_error";
    case Status::Unsupported:
      return "unsupported";
    case Status::ParseError:
      return "parse_error";
    case Status::LimitExceeded:
      return "limit_exceeded";
    case Status::ValidationFailed:
      return "validation_failed";
    case Status::Cancelled:
      return "cancelled";
    case Status::Internal:
      return "internal";
    case Status::NotFound:
      return "not_found";
    case Status::Timeout:
      return "timeout";
    case Status::Closed:
      return "closed";
    case Status::PermissionDenied:
      return "permission_denied";
    case Status::AlreadyExists:
      return "already_exists";
    case Status::InvalidState:
      return "invalid_state";
    case Status::Failed:
      return "failed";
    }
    return "unknown";
  }

  class AUXID_API AU_SEND("owns its text") AU_SYNC("const functions only read") Error
  {
public:
    ErrorDomain domain = ErrorDomain::Generic;
    i32 code = 0;
    Option<String> message{};

    Error() = default;

    Error(ErrorDomain err_domain, i32 err_code) : domain(err_domain), code(err_code)
    {
    }

    Error(ErrorDomain err_domain, i32 err_code, String msg)
        : domain(err_domain), code(err_code), message(std::move(msg))
    {
    }

    // Implicit on purpose: keeps bare fail("...") and fail(String::format(...))
    // working as Generic errors (D-008 ruling: app-level ergonomics matter).
    AU_IMPLICIT Error(String msg) : message(std::move(msg))
    {
    }

    AU_IMPLICIT Error(StringView msg) : message(String(msg))
    {
    }

    AU_IMPLICIT Error(AU_NULL_TERMINATED const char *msg) : message(String(msg))
    {
    }

    [[nodiscard]] static auto os(i32 err_code) -> Error
    {
      return Error(ErrorDomain::Os, err_code);
    }

#if !AUXID_FREESTANDING
    // Captures errno (POSIX) / GetLastError() (Windows) at the call site.
    [[nodiscard]] static auto os_last() -> Error;
#endif

    [[nodiscard]] static auto app(i32 err_code, StringView msg) -> Error
    {
      return Error(ErrorDomain::App, err_code, String(msg));
    }

    // For libraries. fail(Status::NotFound, "there is no '{}'", name) is the short form.
    [[nodiscard]] static auto with_status(Status status, String msg) -> Error
    {
      return Error(ErrorDomain::Status, static_cast<i32>(status), std::move(msg));
    }

    // The number for a caller that has to decide what to do. Works for every error, wherever it comes from, and is
    // never Ok. Errors without a number, such as fail("..."), are Failed.
    [[nodiscard]] auto status() const -> Status;

    // What the try_ functions of the containers return. Has no text, because that could need memory.
    [[nodiscard]] static auto out_of_memory() noexcept -> Error
    {
      return Error(ErrorDomain::Memory, 0);
    }

    // What checked_add and the like return. Has no text, so that it costs little.
    [[nodiscard]] static auto arithmetic() noexcept -> Error
    {
      return Error(ErrorDomain::Arithmetic, 0);
    }

    // Context chaining, outermost first: open(path).ctx("loading config")
    // describes as "fs/2: loading config: open: ...". Allocates only when
    // called — the plain error path stays allocation-free.
    [[nodiscard]] auto ctx(StringView context) && -> Error
    {
      if (message.has_value())
      {
        const String &inner = *message;
        String combined{};
        combined.reserve(context.size() + 2 + inner.size());
        combined.append(context);
        combined.append(": ");
        combined.append(inner);
        message = std::move(combined);
      }
      else
      {
        message = String(context);
      }
      return std::move(*this);
    }

    AU_NULL_TERMINATED [[nodiscard]] auto domain_name() const -> const char *
    {
      switch (domain)
      {
      case ErrorDomain::Generic:
        return "generic";
      case ErrorDomain::Os:
        return "os";
      case ErrorDomain::Fs:
        return "fs";
      case ErrorDomain::Net:
        return "net";
      case ErrorDomain::Parse:
        return "parse";
      case ErrorDomain::App:
        return "app";
      case ErrorDomain::Memory:
        return "memory";
      case ErrorDomain::Arithmetic:
        return "arithmetic";
      case ErrorDomain::Status:
        return "status";
      }
      return "unknown";
    }

    // "os/2: loading config: open: no such file", or "not_found: there is no such device" with a status. A bare
    // Generic message renders as just the message.
    // Built by hand rather than with String::format, so it is the same in libauxid-core.
    [[nodiscard]] auto describe() const -> String
    {
      if (domain == ErrorDomain::Generic && code == 0 && message.has_value())
        return (*message).clone();

      if (domain == ErrorDomain::Status)
      {
        const StringView known(status_name(static_cast<Status>(code)));
        if (known != "unknown")
        {
          String text(known);
          if (message.has_value())
          {
            text.append(": ");
            text.append(*message);
          }
          return text;
        }
      }

      // Decimal digits of code, last digit first; i32 needs at most 10 and a sign.
      char digits[11] = {};
      usize count = 0;
      u32 magnitude = code < 0 ? 0u - static_cast<u32>(code) : static_cast<u32>(code);
      do
      {
        // SAFETY: count stays below 10, because a u32 has at most 10 decimal digits.
        AU_UNSAFE digits[count++] = static_cast<char>('0' + magnitude % 10);
        magnitude /= 10;
      } while (magnitude != 0);
      if (code < 0)
      {
        // SAFETY: count is at most 10 here, and the buffer holds 11.
        AU_UNSAFE digits[count++] = '-';
      }

      String out{};
      const StringView name(domain_name());
      out.reserve(name.size() + 1 + count + (message.has_value() ? 2 + (*message).size() : 0));
      out.append(name);
      out.append("/");
      while (count > 0)
      {
        // SAFETY: count indexes the digits written above.
        AU_UNSAFE out.append(StringView(&digits[--count], 1));
      }
      if (message.has_value())
      {
        out.append(": ");
        out.append(*message);
      }
      return out;
    }
  };
} // namespace au

export namespace au
{
  // D-008: the default error type is the structured au::Error. ResultT<T, E>
  // stays fully generic for callers that want their own E.
  template<typename T> using Result = ResultT<T, Error>;
} // namespace au

export namespace au
{
  // Arithmetic for numbers that come from outside. A result that does not fit is an error, not the end of the program:
  //
  //   const u32 bytes = AU_TRY(checked_mul(count, sizeof(Pixel)));
  //
  // The operands may have different types. The result has that of the first one.
  template<typename T>
  concept CheckedInteger = std::integral<T> && !std::same_as<std::remove_cv_t<T>, bool>;

  // a + b in the type of a, or an error if it does not fit.
  template<CheckedInteger T, CheckedInteger U> [[nodiscard]] auto checked_add(T a, U b) -> Result<T>
  {
    T out{};
    if (__builtin_add_overflow(a, b, &out))
      return fail(Error::arithmetic());
    return out;
  }

  // a - b in the type of a, or an error if it does not fit.
  template<CheckedInteger T, CheckedInteger U> [[nodiscard]] auto checked_sub(T a, U b) -> Result<T>
  {
    T out{};
    if (__builtin_sub_overflow(a, b, &out))
      return fail(Error::arithmetic());
    return out;
  }

  // a * b in the type of a, or an error if it does not fit.
  template<CheckedInteger T, CheckedInteger U> [[nodiscard]] auto checked_mul(T a, U b) -> Result<T>
  {
    T out{};
    if (__builtin_mul_overflow(a, b, &out))
      return fail(Error::arithmetic());
    return out;
  }

  // The number that a text says, such as "42" or "-7". Anything else in the text is an error, also a space or a '+',
  // and so is a number that does not fit. "-0" is 0. parse_digits() takes no sign.
  //
  //   const u16 port = AU_TRY(parse_int<u16>(text));
  template<CheckedInteger T> [[nodiscard]] auto parse_int(StringView text, u32 base = 10) -> Result<T>
  {
    AU_REQUIRES(base >= 2 && base <= 36);
    const bool negative = std::is_signed_v<T> && text.starts_with("-");
    const StringView digits = text.substr(negative ? 1 : 0);
    if (digits.empty())
      return fail(Error(ErrorDomain::Parse, 0, "not a number"));
    T out{};
    bool fits = true;
    for (const char c : digits)
    {
      u32 digit = base;
      if (c >= '0' && c <= '9')
        digit = static_cast<u32>(c - '0');
      else if (c >= 'a' && c <= 'z')
        digit = static_cast<u32>(c - 'a') + 10;
      else if (c >= 'A' && c <= 'Z')
        digit = static_cast<u32>(c - 'A') + 10;
      if (digit >= base)
        return fail(Error(ErrorDomain::Parse, 0, "not a number"));
      // Below 0 from the start, because there is one more number there.
      fits = fits && !__builtin_mul_overflow(out, base, &out) &&
             !(negative ? __builtin_sub_overflow(out, digit, &out) : __builtin_add_overflow(out, digit, &out));
    }
    if (!fits)
      return fail(Error::arithmetic());
    return out;
  }

  // As parse_int, but takes digits only, whatever T is: "-7", "-0" and "+7" are errors.
  //
  //   const i64 seconds = AU_TRY(parse_digits<i64>(text));
  template<CheckedInteger T> [[nodiscard]] auto parse_digits(StringView text, u32 base = 10) -> Result<T>
  {
    if (text.starts_with("-"))
      return fail(Error(ErrorDomain::Parse, 0, "not a number"));
    return parse_int<T>(text, base);
  }

  // From one kind of number to another. A floating-point number loses its fraction, and NaN is an error.
  template<CheckedInteger T, typename From>
    requires(CheckedInteger<From> || std::floating_point<From>)
  [[nodiscard]] auto checked_cast(From x) -> Result<T>
  {
    using Limits = std::numeric_limits<T>;
    if constexpr (std::floating_point<From>)
    {
      // A power of two, which every floating-point type can hold. The largest T itself might be rounded up to it.
      constexpr From above = static_cast<From>(static_cast<T>(T{1} << (Limits::digits - 1))) * From{2};
      const bool fits = Limits::is_signed ? x >= -above && x < above : x > From{-1} && x < above;
      if (!fits)
        return fail(Error::arithmetic());
      return static_cast<T>(x);
    }
    else
    {
      T out{};
      if (__builtin_add_overflow(x, From{0}, &out))
        return fail(Error::arithmetic());
      return out;
    }
  }

  // a / b, or an error if b is 0 or does not fit in the type of a, or if the result does not fit.
  template<CheckedInteger T, CheckedInteger U> [[nodiscard]] auto checked_div(T a, U b) -> Result<T>
  {
    const T divisor = AU_TRY(checked_cast<T>(b));
    if (divisor == 0)
      return fail(Error::arithmetic());
    if constexpr (std::signed_integral<T>)
      if (a == std::numeric_limits<T>::min() && divisor == -1)
        return fail(Error::arithmetic());
    return static_cast<T>(a / divisor);
  }

  // The remainder of a / b, or an error if b is 0 or does not fit in the type of a.
  template<CheckedInteger T, CheckedInteger U> [[nodiscard]] auto checked_rem(T a, U b) -> Result<T>
  {
    const T divisor = AU_TRY(checked_cast<T>(b));
    if (divisor == 0)
      return fail(Error::arithmetic());
    if constexpr (std::signed_integral<T>)
      if (divisor == -1)
        return T{0};
    return static_cast<T>(a % divisor);
  }
} // namespace au

export namespace au::containers
{
  template<typename T> using Result = ::au::ResultT<T, ::au::Error>;

  template<memory::AllocatorHandle A>
  auto BasicString<A>::try_reserve(usize new_cap) -> ResultT<void, Error>
    requires memory::FallibleAllocator<A>
  {
    const usize old_cap = get_capacity();
    if (new_cap <= old_cap)
      return {};
    if (new_cap > static_cast<usize>(-1) / 4)
      return fail(Error::out_of_memory());

    const usize len = get_size();
    // SAFETY: the new block is larger than the old one, so the chars and their terminator fit. The old one came from
    // m_allocator with this size, and is_short() says if there is one.
    AU_UNSAFE
    {
      char *fresh =
          AU_TRIED_OUT ? alloc_chars(new_cap + 1) : static_cast<char *>(m_allocator.try_alloc(new_cap + 1, 1));
      if (!fresh)
        return fail(Error::out_of_memory());
      compiler::memcpy(fresh, get_data(), len + 1);
      if (!is_short())
        free_chars(m_storage.l.ptr, old_cap + 1);
      m_storage.l.ptr = fresh;
      m_storage.l.size = len;
      set_long_capacity(new_cap);
    }
    return {};
  }

  template<memory::AllocatorHandle A>
  // SAFETY: larger has a copy of the handle, and not a borrow of this one. So it can take the place of this string.
  AU_UNSAFE auto BasicString<A>::try_append(StringView text) -> ResultT<void, Error>
    requires memory::FallibleAllocator<A>
  {
    const usize len = get_size();
    if (text.size() > get_capacity() - len)
    {
      if (text.size() > static_cast<usize>(-1) / 4 - len)
        return fail(Error::out_of_memory());
      // text may be a part of this string, so the old buffer stays until everything is copied.
      const usize wanted = len + text.size();
      const usize twice = get_capacity() * 2;
      BasicString larger(m_allocator);
      if (twice <= wanted || larger.try_reserve(twice).is_err())
        AU_TRY_DISCARD(larger.try_reserve(wanted));
      larger.append(StringView(*this));
      larger.append(text);
      *this = std::move(larger);
      return {};
    }
    append(text);
    return {};
  }

  template<memory::AllocatorHandle A>
  auto BasicString<A>::try_push_back(char c) -> ResultT<void, Error>
    requires memory::FallibleAllocator<A>
  {
    return try_append(view_of(c));
  }
} // namespace au::containers

export namespace au::containers
{
  template<typename T, typename IndexT, typename AllocatorT = memory::HeapAllocator>
    requires memory::AllocatorHandle<AllocatorT>
  class AU_SEND("owns its elements", send) AU_SYNC("const functions only read", sync) CompactVecBase
  {
public:
    using value_type = T;
    using size_type = IndexT;
    using difference_type = std::make_signed_t<IndexT>;
    using reference = T &;
    using const_reference = const T &;
    using pointer = T *;
    using const_pointer = const T *;
    using iterator = T *;
    using const_iterator = const T *;
    using reverse_iterator = std::reverse_iterator<iterator>;
    using const_reverse_iterator = std::reverse_iterator<const_iterator>;

    constexpr CompactVecBase() noexcept
      requires std::default_initializable<AllocatorT>
    = default;

    explicit CompactVecBase(AllocatorT alloc) noexcept : m_allocator(std::move(alloc))
    {
    }

    explicit CompactVecBase(size_type init_size, const T &init_value = T{})
      requires std::default_initializable<AllocatorT>
    {
      resize(init_size, init_value);
    }

    // SAFETY: the list exists during this call.
    AU_UNSAFE CompactVecBase(std::initializer_list<T> init)
      requires std::default_initializable<AllocatorT>
    {
      if (init.size() > MAX_SIZE)
        panic("CompactVecBase: more elements than the index type can count");
      reserve_exact(static_cast<size_type>(init.size()));
      if constexpr (std::is_trivially_copyable_v<T>)
      {
        // T is trivially copyable, and the buffer was reserved for init.size() elements.
        if (init.size() > 0)
          compiler::memcpy(m_data, init.begin(), init.size() * sizeof(T));
        m_size = static_cast<size_type>(init.size());
      }
      else
      {
        for (const auto &item : init)
          push_back(item);
      }
    }

    CompactVecBase(CompactVecBase &&other) noexcept
        : m_data(other.m_data), m_size(other.m_size), m_capacity(other.m_capacity),
          m_allocator(std::move(other.m_allocator))
    {
      other.m_data = nullptr;
      other.m_size = 0;
      other.m_capacity = 0;
    }

    auto operator=(CompactVecBase &&other) noexcept -> CompactVecBase &
    {
      if (this != &other)
      {
        clear();
        // SAFETY: m_data came from m_allocator with this size, and nothing uses it any more.
        AU_UNSAFE if (m_data) m_allocator.free(m_data, m_capacity * sizeof(T), alignof(T));
        m_allocator = std::move(other.m_allocator);
        m_data = other.m_data;
        m_size = other.m_size;
        m_capacity = other.m_capacity;
        other.m_data = nullptr;
        other.m_size = 0;
        other.m_capacity = 0;
      }
      return *this;
    }

    // Copies keep the source's allocator, as moves do: the copy constructor
    // takes it and copy assignment switches to it (releasing the old buffer
    // through the old allocator first). When both sides already share one
    // allocator the buffer is kept and reused.
    // SAFETY: handles to one allocator may be copied, and free nothing themselves.
    AU_UNSAFE CompactVecBase(const CompactVecBase &other) : m_allocator(other.m_allocator)
    {
      reserve_exact(other.m_size);
      if constexpr (std::is_trivially_copyable_v<T>)
      {
        // SAFETY: T is trivially copyable, and the buffer was reserved for other.m_size elements.
        AU_UNSAFE if (other.m_size > 0) compiler::memcpy(m_data, other.m_data, other.m_size * sizeof(T));
        m_size = other.m_size;
      }
      else
      {
        // SAFETY: the buffer was reserved for other.m_size elements, and none is alive yet.
        AU_UNSAFE for (size_type i = 0; i < other.m_size; ++i) au::construct_at(&m_data[i], other.m_data[i]);
        m_size = other.m_size;
      }
    }

    auto operator=(const CompactVecBase &other) -> CompactVecBase &
    {
      if (this != &other)
      {
        clear();
        if (!memory::same_allocator(m_allocator, other.m_allocator))
        {
          // SAFETY: m_data came from m_allocator with this size, and nothing uses it any more.
          AU_UNSAFE if (m_data) m_allocator.free(m_data, m_capacity * sizeof(T), alignof(T));
          m_data = nullptr;
          m_capacity = 0;
          // SAFETY: handles to one allocator may be copied, and free nothing themselves.
          AU_UNSAFE m_allocator = other.m_allocator;
        }
        reserve_exact(other.m_size);
        if constexpr (std::is_trivially_copyable_v<T>)
        {
          // SAFETY: T is trivially copyable, and the buffer was reserved for other.m_size elements.
          AU_UNSAFE if (other.m_size > 0) compiler::memcpy(m_data, other.m_data, other.m_size * sizeof(T));
          m_size = other.m_size;
        }
        else
        {
          // SAFETY: the buffer was reserved for other.m_size elements, and none is alive yet.
          AU_UNSAFE for (size_type i = 0; i < other.m_size; ++i) au::construct_at(&m_data[i], other.m_data[i]);
          m_size = other.m_size;
        }
      }
      return *this;
    }

    [[nodiscard]] auto get_allocator() const noexcept -> const AllocatorT &
    {
      return m_allocator;
    }

    ~CompactVecBase()
    {
      clear();
      // SAFETY: m_data came from m_allocator with this size, and nothing uses it any more.
      AU_UNSAFE if (m_data) m_allocator.free(m_data, m_capacity * sizeof(T), alignof(T));
    }

    template<typename... Args> auto emplace_back(Args &&...args) -> T &
    {
      if (m_size >= m_capacity)
      {
        // The arguments may refer to an element of this vector, so use them before the buffer moves.
        // SAFETY: runs a constructor that the caller chose. What that one needs is checked at the call.
        AU_UNSAFE T value(std::forward<Args>(args)...);
        grow();
        // SAFETY: m_size < m_capacity after grow().
        AU_UNSAFE au::construct_at(&m_data[m_size], std::move(value));
      }
      else
      {
        // SAFETY: m_size < m_capacity.
        AU_UNSAFE au::construct_at(&m_data[m_size], std::forward<Args>(args)...);
      }
      // SAFETY: the element just built.
      AU_UNSAFE return m_data[m_size++];
    }

    auto push_back(const T &val) -> void
    {
      emplace_back(val);
    }

    auto push_back(T &&val) -> void
    {
      emplace_back(std::move(val));
    }

    auto push(const T &val) -> void
    {
      emplace_back(val);
    }

    auto push(T &&val) -> void
    {
      emplace_back(std::move(val));
    }

    auto pop_back() -> void
    {
      if (m_size > 0)
      {
        --m_size;
        if constexpr (!std::is_trivially_destructible_v<T>)
          // SAFETY: m_size was just lowered, so this was the last live element.
          AU_UNSAFE au::destroy_at(&m_data[m_size]);
      }
    }

    auto pop() -> void
    {
      pop_back();
    }

    auto clear() -> void
    {
      if constexpr (!std::is_trivially_destructible_v<T>)
      {
        // SAFETY: the first m_size elements are alive.
        AU_UNSAFE for (size_type i = 0; i < m_size; ++i) au::destroy_at(&m_data[i]);
      }
      m_size = 0;
    }

    auto reserve_exact(size_type new_cap) -> void
    {
      if (new_cap <= m_capacity)
        return;
      reallocate(new_cap);
    }

    auto reserve_at_least(size_type new_cap) -> void
    {
      if (new_cap <= m_capacity)
        return;
      const size_type geom =
          (m_capacity == 0) ? static_cast<size_type>(8) : static_cast<size_type>(m_capacity + (m_capacity / 2) + 1);
      reallocate(geom > new_cap ? geom : new_cap);
    }

    auto reserve(size_type new_cap) -> void
    {
      reserve_at_least(new_cap);
    }

    auto resize(size_type new_size) -> void
    {
      if (new_size > m_size)
      {
        if (new_size > m_capacity)
          reserve_at_least(new_size);
        // SAFETY: the capacity is at least new_size, and these elements are not alive yet.
        AU_UNSAFE for (size_type i = m_size; i < new_size; ++i) au::construct_at(&m_data[i]);
      }
      else if (new_size < m_size)
      {
        // SAFETY: the first m_size elements are alive.
        AU_UNSAFE if constexpr (!std::is_trivially_destructible_v<T>) for (size_type i = new_size; i < m_size; ++i)
            au::destroy_at(&m_data[i]);
      }
      m_size = new_size;
    }

    auto resize(size_type new_size, const T &fill_val) -> void
    {
      if (new_size > m_capacity)
      {
        // fill_val may be an element of this vector, so copy it before the buffer moves.
        const T value(fill_val);
        reserve_at_least(new_size);
        resize(new_size, value);
        return;
      }
      if (new_size > m_size)
      {
        // SAFETY: the capacity is at least new_size, and these elements are not alive yet.
        AU_UNSAFE for (size_type i = m_size; i < new_size; ++i) au::construct_at(&m_data[i], fill_val);
      }
      else if (new_size < m_size)
      {
        // SAFETY: the first m_size elements are alive.
        AU_UNSAFE if constexpr (!std::is_trivially_destructible_v<T>) for (size_type i = new_size; i < m_size; ++i)
            au::destroy_at(&m_data[i]);
      }
      m_size = new_size;
    }

    [[nodiscard]] auto size() const noexcept -> size_type
    {
      return m_size;
    }

    [[nodiscard]] auto capacity() const noexcept -> size_type
    {
      return m_capacity;
    }

    [[nodiscard]] auto empty() const noexcept -> bool
    {
      return m_size == 0;
    }

    [[nodiscard]] auto data() noexcept -> T *
    {
      return m_data;
    }

    [[nodiscard]] auto data() const noexcept -> const T *
    {
      return m_data;
    }

    auto operator[](size_type idx) -> T &
    {
      if AU_UNLIKELY (idx >= m_size)
        panic("CompactVecBase index out of bounds");
      // SAFETY: idx is below size(), as checked above.
      AU_UNSAFE return m_data[idx];
    }

    auto operator[](size_type idx) const -> const T &
    {
      if AU_UNLIKELY (idx >= m_size)
        panic("CompactVecBase index out of bounds");
      // SAFETY: idx is below size(), as checked above.
      AU_UNSAFE return m_data[idx];
    }

    // Like v[idx], without the bounds check.
    AU_NEEDS_TRUSTED("idx is below size()") [[nodiscard]] auto get_unchecked(size_type idx) -> T &
    {
      AU_REQUIRES(idx < size());
      // SAFETY: the caller keeps idx below size().
      AU_UNSAFE return m_data[idx];
    }

    AU_NEEDS_TRUSTED("idx is below size()") [[nodiscard]] auto get_unchecked(size_type idx) const -> const T &
    {
      AU_REQUIRES(idx < size());
      // SAFETY: the caller keeps idx below size().
      AU_UNSAFE return m_data[idx];
    }

    auto begin() noexcept -> T *
    {
      return m_data;
    }

    auto end() noexcept -> T *
    {
      // SAFETY: the first m_size elements are in the buffer; both are zero without one.
      AU_UNSAFE return m_data + m_size;
    }

    auto begin() const noexcept -> const T *
    {
      return m_data;
    }

    auto end() const noexcept -> const T *
    {
      // SAFETY: the first m_size elements are in the buffer; both are zero without one.
      AU_UNSAFE return m_data + m_size;
    }

    auto cbegin() const noexcept -> const_iterator
    {
      return begin();
    }

    auto cend() const noexcept -> const_iterator
    {
      return end();
    }

    auto back() -> T &
    {
      if AU_UNLIKELY (m_size == 0)
        panic("CompactVecBase: called back() on an empty vector");
      // SAFETY: not empty, as checked above.
      AU_UNSAFE return m_data[m_size - 1];
    }

    auto back() const -> const T &
    {
      if AU_UNLIKELY (m_size == 0)
        panic("CompactVecBase: called back() on an empty vector");
      // SAFETY: not empty, as checked above.
      AU_UNSAFE return m_data[m_size - 1];
    }

    AU_IMPLICIT operator std::span<T>()
    {
      // SAFETY: m_data holds m_size elements.
      AU_UNSAFE return std::span<T>(m_data, m_size);
    }

    AU_IMPLICIT operator std::span<const T>() const
    {
      // SAFETY: m_data holds m_size elements.
      AU_UNSAFE return std::span<const T>(m_data, m_size);
    }

    [[nodiscard]] auto as_span() -> std::span<T>
    {
      // SAFETY: m_data holds m_size elements.
      AU_UNSAFE return std::span<T>(m_data, m_size);
    }

    [[nodiscard]] auto as_span() const -> std::span<const T>
    {
      // SAFETY: m_data holds m_size elements.
      AU_UNSAFE return std::span<const T>(m_data, m_size);
    }

    // The functions that start with try_ return ErrorDomain::Memory if there is not enough memory, and the vector is
    // unchanged then. Only the memory of the vector itself is meant: copying an element may need more.

    // Makes room for new_cap elements in total. Until there are that many, adding elements needs no memory.
    [[nodiscard]] auto try_reserve(size_type new_cap) -> Result<void>
      requires memory::FallibleAllocator<AllocatorT>
    {
      if (new_cap <= m_capacity)
        return {};
      const size_type more = static_cast<size_type>(m_capacity / 2 + 1);
      const size_type geom = m_capacity == 0                 ? static_cast<size_type>(8)
                             : MAX_SIZE - m_capacity >= more ? static_cast<size_type>(m_capacity + more)
                                                             : static_cast<size_type>(MAX_SIZE);
      // SAFETY: both capacities are larger than the one of now, and so than m_size.
      AU_UNSAFE if ((geom > new_cap && try_reallocate(geom)) || try_reallocate(new_cap)) return {};
      return fail(Error::out_of_memory());
    }

    [[nodiscard]] auto try_push_back(T value) -> Result<void>
      requires memory::FallibleAllocator<AllocatorT>
    {
      if (m_size == MAX_SIZE)
        return fail(Error::out_of_memory());
      AU_TRY_DISCARD(try_reserve(static_cast<size_type>(m_size + 1)));
      push_back(std::move(value));
      return {};
    }

private:
    // SAFETY: as for reallocate below. If it returns false, nothing has changed.
    AU_UNSAFE [[nodiscard]] auto try_reallocate(size_type new_cap) -> bool
    {
      if (new_cap > static_cast<usize>(-1) / 2 / sizeof(T))
        return false;
      const usize bytes = static_cast<usize>(new_cap) * sizeof(T);
      if constexpr (std::is_trivially_copyable_v<T> &&
                    requires { m_allocator.try_realloc(nullptr, usize{0}, usize{0}, usize{0}); })
      {
        if (m_data)
        {
          void *larger = m_allocator.try_realloc(m_data, m_capacity * sizeof(T), bytes, alignof(T));
          if (!larger)
            return false;
          m_data = static_cast<T *>(larger);
          m_capacity = new_cap;
          return true;
        }
      }
      void *fresh = m_allocator.try_alloc(bytes, alignof(T));
      if (!fresh)
        return false;
      move_to(static_cast<T *>(fresh), new_cap);
      return true;
    }

    // SAFETY: new_cap is larger than m_size, and each block has the size and alignment for its elements.
    AU_UNSAFE auto reallocate(size_type new_cap) -> void
    {
      // Otherwise the number of bytes could wrap around, and the block would be too small.
      if (new_cap > static_cast<usize>(-1) / 2 / sizeof(T))
        panic("Vec: too many elements");
      if constexpr (std::is_trivially_copyable_v<T>)
      {
        if (m_data)
        {
          m_data =
              static_cast<T *>(m_allocator.realloc(m_data, m_capacity * sizeof(T), new_cap * sizeof(T), alignof(T)));
          m_capacity = new_cap;
          return;
        }
      }
      move_to(static_cast<T *>(m_allocator.alloc(new_cap * sizeof(T), alignof(T))), new_cap);
    }

    // SAFETY: new_data is a new block for new_cap elements, which is more than m_size. Every element moves there and is
    // destroyed once in the old block, which is freed with the size it had.
    AU_UNSAFE auto move_to(T *new_data, size_type new_cap) -> void
    {
      if (m_data)
      {
        if constexpr (std::is_trivially_copyable_v<T>)
        {
          compiler::memcpy(new_data, m_data, m_size * sizeof(T));
        }
        else
        {
          for (size_type i = 0; i < m_size; ++i)
          {
            au::construct_at(&new_data[i], std::move(m_data[i]));
            au::destroy_at(&m_data[i]);
          }
        }
        // SAFETY: m_data came from m_allocator with this size, and nothing uses it any more.
        AU_UNSAFE m_allocator.free(m_data, m_capacity * sizeof(T), alignof(T));
      }
      m_data = new_data;
      m_capacity = new_cap;
    }

    static constexpr usize MAX_SIZE = static_cast<size_type>(-1);

    auto grow() -> void
    {
      if (m_size == MAX_SIZE)
        panic("CompactVecBase: more elements than the index type can count");
      reserve_at_least(static_cast<size_type>(m_size + 1));
    }

    // SAFETY: a block from m_allocator, which only this object has and the destructor frees.
    AU_UNSAFE T *m_data = nullptr;
    size_type m_size = 0;
    size_type m_capacity = 0;
    AUXID_NO_UNIQUE_ADDRESS AllocatorT m_allocator{};
  };

  template<typename T, typename IndexT = u32, typename AllocatorT = memory::HeapAllocator>
  using VecT = CompactVecBase<T, IndexT, AllocatorT>;
} // namespace au::containers

export namespace au
{
  // Vec is std::vector in libauxid. libauxid-core has no <vector>, so there Vec is a CompactVec
  // with a usize index. Code that sticks to push_back, emplace_back, pop_back, back, operator[],
  // data, size, empty, clear, reserve, resize and iteration builds against either.
#if AUXID_FREESTANDING
  template<typename T, memory::AllocatorHandle A = memory::HeapAllocator>
  using Vec = containers::CompactVecBase<T, usize, A>;
#else
  // This is std::vector, with all of its members, and with Auxid's allocator.
  template<typename T, memory::AllocatorHandle A = memory::HeapAllocator>
  using Vec = std::vector<T, memory::StdAllocatorAdapter<T, A>>;
#endif

  // std::vector has no functions that report running out of memory, so these are not members. They return
  // ErrorDomain::Memory then, and the vector is unchanged. Only the memory of the vector itself is meant: copying an
  // element may need more.

  // Makes room for new_cap elements in total. Until there are that many, adding elements needs no memory.
  template<typename T, memory::AllocatorHandle A>
    requires memory::FallibleAllocator<A>
  [[nodiscard]] auto try_reserve(Vec<T, A> &vec, usize new_cap) -> Result<void>
  {
#if AUXID_FREESTANDING
    return vec.try_reserve(new_cap);
#else
    if (new_cap <= vec.capacity())
      return {};
    // Half of what the largest object may have, so that the size in bytes does not overflow.
    const usize most = std::min<usize>(vec.max_size(), static_cast<usize>(-1) / 2 / sizeof(T));
    if (new_cap > most)
      return fail(Error::out_of_memory());
    // More than asked for, so that adding elements one by one stays fast. If there is no memory for that, only that many.
    const usize larger = vec.capacity() + std::min(vec.capacity() / 2 + 1, most - vec.capacity());
    const usize wanted = std::min(most, std::max(std::max(new_cap, larger), usize{8}));
    if (memory::detail::reserve_or_fail(vec, wanted) ||
        (wanted != new_cap && memory::detail::reserve_or_fail(vec, new_cap)))
      return {};
    return fail(Error::out_of_memory());
#endif
  }

  template<typename T, memory::AllocatorHandle A>
    requires memory::FallibleAllocator<A>
  [[nodiscard]] auto try_push_back(Vec<T, A> &vec, std::type_identity_t<T> value) -> Result<void>
  {
    if (vec.size() == vec.capacity())
      AU_TRY_DISCARD(try_reserve(vec, vec.size() + 1));
    vec.push_back(std::move(value));
    return {};
  }

  // ---- Sorting

  // What sort() and the others take: a Vec, a Span, an array and so on, also as a member or behind a guard.
  template<typename C>
  concept Sortable = std::ranges::contiguous_range<C> && std::ranges::sized_range<C> &&
                     (std::is_lvalue_reference_v<C> || std::ranges::borrowed_range<C>) &&
                     std::movable<std::ranges::range_value_t<C>> &&
                     !std::is_const_v<std::remove_reference_t<std::ranges::range_reference_t<C>>>;

  namespace detail
  {
    // SAFETY: at() checks every index. Elements are only moved to other places, and each place has one again before
    // the comparison sees it or this returns. items is the only borrow of them.
    template<typename T, typename Before> AU_UNSAFE auto merge_sort(std::span<T> items, Before &before) -> void
    {
      constexpr usize RUN = 12; // Short parts are sorted by moving each element to its place.
      const auto at = [items](usize i) -> T & {
        if (i >= items.size())
          compiler::trap();
        return items.data()[i];
      };
      for (usize start = 0; start < items.size(); start += RUN)
        for (usize i = start + 1; i < items.size() && i < start + RUN; ++i)
        {
          if (!before(std::as_const(at(i)), std::as_const(at(i - 1))))
            continue;
          T moved = std::move(at(i));
          usize to = i;
          do
          {
            at(to) = std::move(at(to - 1));
            --to;
          } while (to > start && before(std::as_const(moved), std::as_const(at(to - 1))));
          at(to) = std::move(moved);
        }
      Vec<T> left;
      for (usize width = RUN; width < items.size(); width *= 2)
        for (usize start = 0; items.size() - start > width;
             start += (items.size() - start > 2 * width ? 2 * width : items.size() - start))
        {
          const usize middle = start + width;
          const usize end = items.size() - middle > width ? middle + width : items.size();
          if (!before(std::as_const(at(middle)), std::as_const(at(middle - 1))))
            continue; // In order already.
          left.clear();
          for (usize i = start; i < middle; ++i)
            left.push_back(std::move(at(i)));
          usize out = start;
          usize right = middle;
          for (usize i = 0; i < left.size(); ++out)
            if (right < end && before(std::as_const(at(right)), std::as_const(left[i])))
              at(out) = std::move(at(right++));
            else
              at(out) = std::move(left[i++]);
        }
    }
  } // namespace detail

  // Sorts with a comparison of your own, which says whether its first argument comes before the second. What is equal
  // stays in its order. Unlike std::sort, it never leaves the container: a comparison that contradicts itself, such as
  // one with <=, only gives another order.
  //
  //   sort_by(people, [&](const Person &a, const Person &b) -> bool { return names[a.id] < names[b.id]; });
  template<typename C, typename Before>
    requires Sortable<C> &&
             std::predicate<Before &, const std::ranges::range_value_t<C> &, const std::ranges::range_value_t<C> &>
  // SAFETY: items may be a span itself. It is only used during this call.
  AU_UNSAFE auto sort_by(C &&items, Before before) -> void
  {
    detail::merge_sort(std::span<std::ranges::range_value_t<C>>(items), before);
  }

  // Sorts from the smallest to the largest, by `<`. What is equal stays in its order.
  //
  //   sort(task.dependencies);
  template<typename C>
    requires Sortable<C> && std::totally_ordered<std::ranges::range_value_t<C>>
  // SAFETY: as above.
  AU_UNSAFE auto sort(C &&items) -> void
  {
    using T = std::ranges::range_value_t<C>;
    const auto before = [](const T &a, const T &b) -> bool { return a < b; };
    detail::merge_sort(std::span<T>(items), before);
  }

  // Sorts, and keeps only one of what is equal.
  //
  //   sort_unique(task.dependencies);
  template<typename T, typename A>
    requires std::movable<T> && std::totally_ordered<T>
  auto sort_unique(Vec<T, A> &items) -> void
  {
    sort(items);
    usize kept = 0;
    for (usize i = 0; i < items.size(); ++i)
      if (kept == 0 || !(items[i] == items[kept - 1]))
      {
        if (i != kept)
          // SAFETY: two different elements. What stays behind gets a new value or is removed below.
          AU_UNSAFE items[kept] = std::move(items[i]);
        ++kept;
      }
    while (items.size() > kept)
      items.pop_back();
  }

  template<typename T, memory::AllocatorHandle A = memory::HeapAllocator>
  using TinyVec = containers::CompactVecBase<T, u16, A>;

  template<typename T, memory::AllocatorHandle A = memory::HeapAllocator>
  using CompactVec = containers::CompactVecBase<T, u32, A>;
} // namespace au

export namespace au
{
  template<typename T, typename I, typename A>
  [[nodiscard]] inline auto clone(const containers::CompactVecBase<T, I, A> &v) -> containers::CompactVecBase<T, I, A>
  {
    return v;
  }

  template<typename T, typename I, typename A>
  inline auto reserve_exact(containers::CompactVecBase<T, I, A> &v, I n) -> void
  {
    v.reserve_exact(n);
  }

  template<typename T, typename I, typename A>
  inline auto reserve_at_least(containers::CompactVecBase<T, I, A> &v, I n) -> void
  {
    v.reserve_at_least(n);
  }

  template<typename T, typename I, typename A> inline auto push(containers::CompactVecBase<T, I, A> &v, T &&x) -> void
  {
    v.push(std::forward<T>(x));
  }

  template<typename T, typename I, typename A>
  inline auto push(containers::CompactVecBase<T, I, A> &v, const T &x) -> void
  {
    v.push(x);
  }

  template<typename T, typename I, typename A> inline auto pop(containers::CompactVecBase<T, I, A> &v) -> void
  {
    v.pop();
  }
} // namespace au

#if !AUXID_FREESTANDING
export namespace au
{
  template<typename T, typename A> [[nodiscard]] inline auto clone(const std::vector<T, A> &v) -> std::vector<T, A>
  {
    return v;
  }

  template<typename T, typename A>
  inline auto reserve_exact(std::vector<T, A> &v, typename std::vector<T, A>::size_type n) -> void
  {
    v.reserve(n);
  }

  template<typename T, typename A>
  inline auto reserve_at_least(std::vector<T, A> &v, typename std::vector<T, A>::size_type n) -> void
  {
    if (n <= v.capacity())
      return;
    const auto geom = v.capacity() + (v.capacity() / 2) + 1;
    v.reserve(geom > n ? geom : n);
  }

  template<typename T, typename A> inline auto push(std::vector<T, A> &v, T &&x) -> void
  {
    v.push_back(std::forward<T>(x));
  }

  template<typename T, typename A> inline auto push(std::vector<T, A> &v, const T &x) -> void
  {
    v.push_back(x);
  }

  template<typename T, typename A> inline auto pop(std::vector<T, A> &v) -> void
  {
    if (!v.empty())
      v.pop_back();
  }

  template<typename T, typename A> [[nodiscard]] inline auto as_span(std::vector<T, A> &v) noexcept -> std::span<T>
  {
    return std::span<T>(v);
  }

  template<typename T, typename A>
  [[nodiscard]] inline auto as_span(const std::vector<T, A> &v) noexcept -> std::span<const T>
  {
    return std::span<const T>(v);
  }
} // namespace au
#endif

export namespace au::containers
{
  inline constexpr u32 INDEX_INVALID = UINT32_MAX;

  AU_NEEDS_TRUSTED("data has len readable bytes")

  [[nodiscard]] auto hash_bytes(const void *data, usize len, u64 seed = 0) noexcept -> u64
  {
    // SAFETY: only reads the len bytes.
    AU_UNSAFE return ::wyhash(data, len, seed, ::_wyp);
  }

  namespace detail
  {
    [[nodiscard]] inline constexpr auto int_mix(u64 x) noexcept -> u64
    {
      auto t = x * 11400714819323198485ULL;
      t ^= (t >> 32);
      return t;
    }

    [[nodiscard]] inline auto wymix(u64 a, u64 b) noexcept -> u64
    {
#if defined(_MSC_VER) && defined(_M_X64)
      u64 hi = 0;
      // SAFETY: a multiplication of the processor that writes the upper half to hi.
      AU_UNSAFE const u64 lo = _umul128(a, b, &hi);
      return lo ^ hi;
#elif defined(__SIZEOF_INT128__)
      __uint128_t r = static_cast<__uint128_t>(a) * static_cast<__uint128_t>(b);
      return static_cast<u64>(r) ^ static_cast<u64>(r >> 64);
#else
      const u64 ha = a >> 32, la = a & 0xFFFFFFFFULL;
      const u64 hb = b >> 32, lb = b & 0xFFFFFFFFULL;
      const u64 rh = ha * hb;
      const u64 rm0 = ha * lb;
      const u64 rm1 = hb * la;
      const u64 rl = la * lb;
      const u64 t = rl + (rm0 << 32);
      u64 c = static_cast<u64>(t < rl);
      const u64 lo = t + (rm1 << 32);
      c += static_cast<u64>(lo < t);
      const u64 hi = rh + (rm0 >> 32) + (rm1 >> 32) + c;
      return lo ^ hi;
#endif
    }

    [[nodiscard]] auto random_seed_64() noexcept -> u64;
  } // namespace detail

  template<typename T> struct Hash;

  template<typename T>
    requires std::has_unique_object_representations_v<T> && (!std::is_pointer_v<T>)
  struct AU_SEND("has no data") AU_SYNC("has no data") Hash<T>
  {
    [[nodiscard]] auto operator()(const T &val) const noexcept -> u64
    {
      // SAFETY: a value has sizeof(T) bytes, and this T has no padding.
      AU_UNSAFE return hash_bytes(&val, sizeof(T));
    }

    [[nodiscard]] auto operator()(const T &val, u64 seed) const noexcept -> u64
    {
      // SAFETY: a value has sizeof(T) bytes, and this T has no padding.
      AU_UNSAFE return hash_bytes(&val, sizeof(T), seed);
    }
  };

#define AU_DEFINE_INT_HASH(T)                                                                                          \
  template<> struct AU_SEND("has no data") AU_SYNC("has no data") Hash<T>                                              \
  {                                                                                                                    \
    [[nodiscard]] auto operator()(T x) const noexcept -> u64                                                           \
    {                                                                                                                  \
      return detail::int_mix(static_cast<u64>(x));                                                                     \
    }                                                                                                                  \
    [[nodiscard]] auto operator()(T x, u64 seed) const noexcept -> u64                                                 \
    {                                                                                                                  \
      return detail::int_mix(static_cast<u64>(x) ^ seed);                                                              \
    }                                                                                                                  \
  }

  AU_DEFINE_INT_HASH(bool);
  AU_DEFINE_INT_HASH(char);
  AU_DEFINE_INT_HASH(i8);
  AU_DEFINE_INT_HASH(u8);
  AU_DEFINE_INT_HASH(i16);
  AU_DEFINE_INT_HASH(u16);
  AU_DEFINE_INT_HASH(i32);
  AU_DEFINE_INT_HASH(u32);
  AU_DEFINE_INT_HASH(i64);
  AU_DEFINE_INT_HASH(u64);

#undef AU_DEFINE_INT_HASH

  template<typename T> struct AU_SEND("has no data") AU_SYNC("has no data") Hash<T *>
  {
    [[nodiscard]] auto operator()(const T *p) const noexcept -> u64
    {
      // SAFETY: the address is only hashed.
      AU_UNSAFE return detail::int_mix(reinterpret_cast<uintptr_t>(p));
    }

    [[nodiscard]] auto operator()(const T *p, u64 seed) const noexcept -> u64
    {
      // SAFETY: the address is only hashed.
      AU_UNSAFE return detail::int_mix(reinterpret_cast<uintptr_t>(p) ^ seed);
    }
  };

  template<class A> struct AU_SEND("has no data") AU_SYNC("has no data") Hash<BasicString<A>>
  {
    using is_transparent = void;

    [[nodiscard]] auto operator()(StringView sv) const noexcept -> u64
    {
      return hash_string_view(sv);
    }

    [[nodiscard]] auto operator()(AU_NULL_TERMINATED const char *s) const noexcept -> u64
    {
      return hash_string_view(StringView(s));
    }

    [[nodiscard]] auto operator()(StringView sv, u64 seed) const noexcept -> u64
    {
      // SAFETY: a view has size() bytes.
      AU_UNSAFE return hash_bytes(sv.data(), sv.size(), seed);
    }

    [[nodiscard]] auto operator()(AU_NULL_TERMINATED const char *s, u64 seed) const noexcept -> u64
    {
      const StringView sv(s);
      // SAFETY: a view has size() bytes.
      AU_UNSAFE return hash_bytes(sv.data(), sv.size(), seed);
    }
  };

  template<> struct AU_SEND("has no data") AU_SYNC("has no data") Hash<StringView>
  {
    using is_transparent = void;

    [[nodiscard]] auto operator()(StringView sv) const noexcept -> u64
    {
      return hash_string_view(sv);
    }

    [[nodiscard]] auto operator()(AU_NULL_TERMINATED const char *s) const noexcept -> u64
    {
      return hash_string_view(StringView(s));
    }

    [[nodiscard]] auto operator()(StringView sv, u64 seed) const noexcept -> u64
    {
      // SAFETY: a view has size() bytes.
      AU_UNSAFE return hash_bytes(sv.data(), sv.size(), seed);
    }

    [[nodiscard]] auto operator()(AU_NULL_TERMINATED const char *s, u64 seed) const noexcept -> u64
    {
      const StringView sv(s);
      // SAFETY: a view has size() bytes.
      AU_UNSAFE return hash_bytes(sv.data(), sv.size(), seed);
    }
  };

  template<> struct AU_SEND("has no data") AU_SYNC("has no data") Hash<const char *>
  {
    [[nodiscard]] auto operator()(AU_NULL_TERMINATED const char *s) const noexcept -> u64
    {
      return hash_string_view(StringView(s));
    }

    [[nodiscard]] auto operator()(AU_NULL_TERMINATED const char *s, u64 seed) const noexcept -> u64
    {
      const StringView sv(s);
      // SAFETY: a view has size() bytes.
      AU_UNSAFE return hash_bytes(sv.data(), sv.size(), seed);
    }
  };

  template<typename T> struct EqualTo
  {
    constexpr auto operator()(const T &lhs, const T &rhs) const -> bool
    {
      return lhs == rhs;
    }
  };

  template<class A> struct EqualTo<BasicString<A>>
  {
    using is_transparent = void;

    constexpr auto operator()(StringView lhs, StringView rhs) const noexcept -> bool
    {
      return lhs == rhs;
    }
  };

  template<> struct EqualTo<StringView>
  {
    using is_transparent = void;

    constexpr auto operator()(StringView lhs, StringView rhs) const noexcept -> bool
    {
      return lhs == rhs;
    }
  };

  [[nodiscard]] inline auto hash_combine(u64 seed, u64 value) noexcept -> u64
  {
    return seed ^ (detail::int_mix(value) + 0x9E3779B97F4A7C15ULL + (seed << 6) + (seed >> 2));
  }

  template<typename It>
  AU_NEEDS_TRUSTED("first and last are a valid range")
  [[nodiscard]] inline auto hash_combine_range(u64 seed, It first, It last) noexcept -> u64
  {
    using value_type = std::remove_cvref_t<decltype(*first)>;
    Hash<value_type> hasher{};
    // SAFETY: the caller passes a valid range.
    AU_UNSAFE for (; first != last; ++first) seed = hash_combine(seed, hasher(*first));
    return seed;
  }

  template<typename K, typename V> struct AU_SEND("has no data") AU_SYNC("has no data") Hash<Pair<K, V>>
  {
    [[nodiscard]] auto operator()(const Pair<K, V> &p) const noexcept -> u64
    {
      const u64 h1 = Hash<K>{}(p.first);
      const u64 h2 = Hash<V>{}(p.second);
      return hash_combine(h1, h2);
    }

    [[nodiscard]] auto operator()(const Pair<K, V> &p, u64 seed) const noexcept -> u64
    {
      const u64 h1 = Hash<K>{}(p.first, seed);
      const u64 h2 = Hash<V>{}(p.second, seed ^ 0xD6E8FEB86659FD93ULL);
      return hash_combine(h1, h2);
    }
  };

  template<typename... Ts> struct AU_SEND("has no data") AU_SYNC("has no data") Hash<std::tuple<Ts...>>
  {
    [[nodiscard]] auto operator()(const std::tuple<Ts...> &t) const noexcept -> u64
    {
      // SAFETY: only makes the empty tag type that carries the indices.
      AU_UNSAFE return hash_impl(t, std::index_sequence_for<Ts...>{});
    }

    [[nodiscard]] auto operator()(const std::tuple<Ts...> &t, u64 seed) const noexcept -> u64
    {
      // SAFETY: only makes the empty tag type that carries the indices.
      AU_UNSAFE return hash_impl_seeded(t, seed, std::index_sequence_for<Ts...>{});
    }

private:
    template<usize... Is>
    [[nodiscard]] static auto hash_impl(const std::tuple<Ts...> &t, std::index_sequence<Is...>) noexcept -> u64
    {
      if constexpr (sizeof...(Ts) == 0)
        return 0;
      else
      {
        u64 seed = 0;
        ((seed = hash_combine(seed, Hash<Ts>{}(std::get<Is>(t)))), ...);
        return seed;
      }
    }

    template<usize... Is>
    [[nodiscard]] static auto hash_impl_seeded(const std::tuple<Ts...> &t, u64 seed,
                                               std::index_sequence<Is...>) noexcept -> u64
    {
      if constexpr (sizeof...(Ts) == 0)
        return seed;
      else
      {
        u64 acc = seed;
        ((acc = hash_combine(acc, Hash<Ts>{}(std::get<Is>(t), seed))), ...);
        return acc;
      }
    }
  };

  template<> struct AU_SEND("has no data") AU_SYNC("has no data") Hash<Span<const u8>>
  {
    [[nodiscard]] auto operator()(Span<const u8> bytes) const noexcept -> u64
    {
      // SAFETY: a view has size() bytes.
      AU_UNSAFE return hash_bytes(bytes.data(), bytes.size());
    }

    [[nodiscard]] auto operator()(Span<const u8> bytes, u64 seed) const noexcept -> u64
    {
      // SAFETY: a view has size() bytes.
      AU_UNSAFE return hash_bytes(bytes.data(), bytes.size(), seed);
    }
  };
} // namespace au::containers

namespace au::containers::swiss
{
  using ctrl_t = u8;

  // 0b1000_0000 = slot has never been occupied.
  // 0b1111_1110 = slot was occupied but its entry was erased.
  // 16 slots loaded per SIMD group.
  inline constexpr ctrl_t kEmpty = static_cast<ctrl_t>(0x80);
  inline constexpr ctrl_t kDeleted = static_cast<ctrl_t>(0xFE);
  inline constexpr usize kGroupWidth = 16;

  [[nodiscard]] inline constexpr auto is_full(ctrl_t c) noexcept -> bool
  {
    return (c & static_cast<ctrl_t>(0x80)) == 0;
  }

  // 7-bit fingerprint stored verbatim in the control array. The highest bit
  // is reserved for the empty/deleted markers.
  [[nodiscard]] inline constexpr auto h2(u64 hash) noexcept -> u8
  {
    return static_cast<u8>(hash & 0x7Fu);
  }

  // Upper-57 bits seed the group probe; H2 sits in the lower 7 so attackers
  // controlling H2 alone do not control also the starting group.
  [[nodiscard]] inline constexpr auto h1(u64 hash) noexcept -> u64
  {
    return hash >> 7;
  }

  // Bitmask over a 16-slot group. ith bit set means slot i matched.
  class BitMask
  {
public:
    constexpr explicit BitMask(u32 mask) noexcept : m_mask(mask)
    {
    }

    [[nodiscard]] constexpr explicit operator bool() const noexcept
    {
      return m_mask != 0;
    }

    [[nodiscard]] constexpr auto any() const noexcept -> bool
    {
      return m_mask != 0;
    }

    [[nodiscard]] constexpr auto lowest() const noexcept -> u32
    {
      return static_cast<u32>(std::countr_zero(m_mask));
    }

    constexpr auto clear_lowest() noexcept -> void
    {
      m_mask &= (m_mask - 1);
    }

    struct Iterator
    {
      u32 m;

      [[nodiscard]] constexpr auto operator*() const noexcept -> u32
      {
        return static_cast<u32>(std::countr_zero(m));
      }

      constexpr auto operator++() noexcept -> Iterator &
      {
        m &= (m - 1);
        return *this;
      }

      [[nodiscard]] constexpr auto operator!=(const Iterator &other) const noexcept -> bool
      {
        return m != other.m;
      }
    };

    [[nodiscard]] constexpr auto begin() const noexcept -> Iterator
    {
      return Iterator{m_mask};
    }

    [[nodiscard]] constexpr auto end() const noexcept -> Iterator
    {
      return Iterator{0};
    }

private:
    u32 m_mask;
  };

  // 16-byte SIMD probe group
  class Group
  {
public:
#if defined(AUXID_HASHMAP_SSE2)
    // SAFETY: the caller passes 16 readable bytes; the load needs no alignment.
    AU_UNSAFE explicit Group(const ctrl_t *p) noexcept : m_vec(_mm_loadu_si128(reinterpret_cast<const __m128i *>(p)))
    {
    }

    // SAFETY: only computes on vectors by value.
    AU_UNSAFE [[nodiscard]] auto match(u8 needle) const noexcept -> BitMask
    {
      const __m128i needle_vec = _mm_set1_epi8(static_cast<char>(needle));
      const __m128i eq = _mm_cmpeq_epi8(needle_vec, m_vec);
      return BitMask(static_cast<u32>(_mm_movemask_epi8(eq)) & 0xFFFFu);
    }

    // SAFETY: only computes on vectors by value.
    AU_UNSAFE [[nodiscard]] auto match_empty() const noexcept -> BitMask
    {
      const __m128i needle_vec = _mm_set1_epi8(static_cast<char>(0x80));
      const __m128i eq = _mm_cmpeq_epi8(needle_vec, m_vec);
      return BitMask(static_cast<u32>(_mm_movemask_epi8(eq)) & 0xFFFFu);
    }

    // SAFETY: only computes on vectors by value.
    AU_UNSAFE [[nodiscard]] auto match_empty_or_deleted() const noexcept -> BitMask
    {
      return BitMask(static_cast<u32>(_mm_movemask_epi8(m_vec)) & 0xFFFFu);
    }

private:
    // SAFETY: a value of 16 bytes.
    AU_UNSAFE __m128i m_vec;

#elif defined(AUXID_HASHMAP_NEON)
    // SAFETY: the caller passes 16 readable bytes.
    AU_UNSAFE explicit Group(const ctrl_t *p) noexcept : m_vec(vld1q_u8(p))
    {
    }

    // SAFETY: only computes on vectors by value.
    AU_UNSAFE [[nodiscard]] auto match(u8 needle) const noexcept -> BitMask
    {
      const uint8x16_t needle_vec = vdupq_n_u8(needle);
      const uint8x16_t eq = vceqq_u8(needle_vec, m_vec);
      return BitMask(neon_movemask(eq));
    }

    // SAFETY: only computes on vectors by value.
    AU_UNSAFE [[nodiscard]] auto match_empty() const noexcept -> BitMask
    {
      const uint8x16_t needle_vec = vdupq_n_u8(static_cast<u8>(0x80));
      const uint8x16_t eq = vceqq_u8(needle_vec, m_vec);
      return BitMask(neon_movemask(eq));
    }

    // SAFETY: only computes on vectors by value.
    AU_UNSAFE [[nodiscard]] auto match_empty_or_deleted() const noexcept -> BitMask
    {
      const uint8x16_t high_bit_mask = vdupq_n_u8(static_cast<u8>(0x80));
      const uint8x16_t high_bit = vandq_u8(m_vec, high_bit_mask);
      const uint8x16_t set = vceqq_u8(high_bit, high_bit_mask);
      return BitMask(neon_movemask(set));
    }

private:
    // SAFETY: a value of 16 bytes.
    AU_UNSAFE uint8x16_t m_vec;

    // SAFETY: only computes on vectors by value.
    AU_UNSAFE [[nodiscard]] static auto neon_movemask(uint8x16_t v) noexcept -> u32
    {
      alignas(16) static constexpr u8 kBitMaskBytes[16] = {0x01, 0x02, 0x04, 0x08, 0x10, 0x20, 0x40, 0x80,
                                                           0x01, 0x02, 0x04, 0x08, 0x10, 0x20, 0x40, 0x80};
      const uint8x16_t bit_mask = vld1q_u8(kBitMaskBytes);
      const uint8x16_t masked = vandq_u8(v, bit_mask);
      const u32 lo = static_cast<u32>(vaddv_u8(vget_low_u8(masked)));
      const u32 hi = static_cast<u32>(vaddv_u8(vget_high_u8(masked)));
      return lo | (hi << 8);
    }

#elif defined(AUXID_HASHMAP_WASM_SIMD128)
    // SAFETY: the caller passes 16 readable bytes.
    AU_UNSAFE explicit Group(const ctrl_t *p) noexcept : m_vec(wasm_v128_load(p))
    {
    }

    // SAFETY: only computes on vectors by value.
    AU_UNSAFE [[nodiscard]] auto match(u8 needle) const noexcept -> BitMask
    {
      const v128_t needle_vec = wasm_i8x16_splat(static_cast<int8_t>(needle));
      const v128_t eq = wasm_i8x16_eq(needle_vec, m_vec);
      return BitMask(static_cast<u32>(wasm_i8x16_bitmask(eq)) & 0xFFFFu);
    }

    // SAFETY: only computes on vectors by value.
    AU_UNSAFE [[nodiscard]] auto match_empty() const noexcept -> BitMask
    {
      const v128_t needle_vec = wasm_i8x16_splat(static_cast<int8_t>(0x80));
      const v128_t eq = wasm_i8x16_eq(needle_vec, m_vec);
      return BitMask(static_cast<u32>(wasm_i8x16_bitmask(eq)) & 0xFFFFu);
    }

    // SAFETY: only computes on vectors by value.
    AU_UNSAFE [[nodiscard]] auto match_empty_or_deleted() const noexcept -> BitMask
    {
      return BitMask(static_cast<u32>(wasm_i8x16_bitmask(m_vec)) & 0xFFFFu);
    }

private:
    v128_t m_vec;

#else
    explicit Group(const ctrl_t *p) noexcept
    {
      // SAFETY: the caller passes 16 readable bytes.
      AU_UNSAFE
      {
        compiler::memcpy(&m_lo, p, sizeof(u64));
        compiler::memcpy(&m_hi, p + 8, sizeof(u64));
      }
    }

    [[nodiscard]] auto match(u8 needle) const noexcept -> BitMask
    {
      const u64 broadcast = 0x0101010101010101ULL * static_cast<u64>(needle);
      const u64 lx = m_lo ^ broadcast;
      const u64 hx = m_hi ^ broadcast;
      const u64 lm = (lx - 0x0101010101010101ULL) & ~lx & 0x8080808080808080ULL;
      const u64 hm = (hx - 0x0101010101010101ULL) & ~hx & 0x8080808080808080ULL;
      return BitMask(pack_high_bits(lm) | (pack_high_bits(hm) << 8));
    }

    [[nodiscard]] auto match_empty() const noexcept -> BitMask
    {
      constexpr u64 broadcast = 0x8080808080808080ULL;
      const u64 lx = m_lo ^ broadcast;
      const u64 hx = m_hi ^ broadcast;
      const u64 lm = (lx - 0x0101010101010101ULL) & ~lx & 0x8080808080808080ULL;
      const u64 hm = (hx - 0x0101010101010101ULL) & ~hx & 0x8080808080808080ULL;
      return BitMask(pack_high_bits(lm) | (pack_high_bits(hm) << 8));
    }

    [[nodiscard]] auto match_empty_or_deleted() const noexcept -> BitMask
    {
      const u64 lm = m_lo & 0x8080808080808080ULL;
      const u64 hm = m_hi & 0x8080808080808080ULL;
      return BitMask(pack_high_bits(lm) | (pack_high_bits(hm) << 8));
    }

private:
    u64 m_lo = 0;
    u64 m_hi = 0;

    [[nodiscard]] static auto pack_high_bits(u64 v) noexcept -> u32
    {
      u32 m = 0;
      m |= static_cast<u32>((v >> 7) & 1u) << 0;
      m |= static_cast<u32>((v >> 15) & 1u) << 1;
      m |= static_cast<u32>((v >> 23) & 1u) << 2;
      m |= static_cast<u32>((v >> 31) & 1u) << 3;
      m |= static_cast<u32>((v >> 39) & 1u) << 4;
      m |= static_cast<u32>((v >> 47) & 1u) << 5;
      m |= static_cast<u32>((v >> 55) & 1u) << 6;
      m |= static_cast<u32>((v >> 63) & 1u) << 7;
      return m;
    }
#endif
  };

  struct ProbeSeq
  {
    usize group_index;
    usize step;
    usize n_groups_mask;

    constexpr ProbeSeq(u64 hash, usize ngm) noexcept
        : group_index(static_cast<usize>(h1(hash)) & ngm), step(0), n_groups_mask(ngm)
    {
    }

    [[nodiscard]] constexpr auto offset() const noexcept -> usize
    {
      return group_index * kGroupWidth;
    }

    constexpr auto next() noexcept -> void
    {
      ++step;
      group_index = (group_index + step) & n_groups_mask;
    }
  };
} // namespace au::containers::swiss

export namespace au::containers
{
  struct PairFirstKeyOf
  {
    template<class P>
    [[nodiscard]] constexpr auto operator()(const P &AU_IN(p) p) const noexcept -> const
        typename P::first_type &AU_IN(p)
    {
      return p.first;
    }
  };

  struct IdentityKeyOf
  {
    template<class T> [[nodiscard]] constexpr auto operator()(const T &AU_IN(v) v) const noexcept -> const T &AU_IN(v)
    {
      return v;
    }
  };

  template<class Hasher, class KeyEq, class Key, class K2>
  concept TransparentLookup = requires { typename Hasher::is_transparent; } && requires {
    typename KeyEq::is_transparent;
  } && requires(const Hasher &h, const KeyEq &e, const K2 &k2, const Key &k) {
    { h(k2) } -> std::convertible_to<u64>;
    { e(k2, k) } -> std::convertible_to<bool>;
  };

  template<class H, class K>
  concept SeedableHasher = requires(const H h, const K &k, u64 s) {
    { h(k, s) } -> std::convertible_to<u64>;
  };

  template<class Entry, class Key, class KeyOf, class Hasher = Hash<Key>, class KeyEq = EqualTo<Key>,
           class AllocatorT = memory::HeapAllocator>
    requires memory::AllocatorHandle<AllocatorT>
  class AU_SEND("owns its elements", send) AU_SYNC("const functions only read", sync) HashTable
  {
public:
    using entry_type = Entry;
    using key_type = Key;
    using size_type = usize;
    using difference_type = isize;
    using reference = Entry &;
    using const_reference = const Entry &;
    using pointer = Entry *;
    using const_pointer = const Entry *;
    using iterator = Entry *;
    using const_iterator = const Entry *;
    using reverse_iterator = std::reverse_iterator<iterator>;
    using const_reverse_iterator = std::reverse_iterator<const_iterator>;

private:
    using ctrl_t = swiss::ctrl_t;
    static constexpr usize kGroupWidth = swiss::kGroupWidth;
    static constexpr usize kCtrlAlign = 16;

    VecT<Entry, usize, AllocatorT> m_entries{};
    // SAFETY: the start of a block that only this object has and the destructor frees.
    AU_UNSAFE ctrl_t *m_ctrl = nullptr;
    // SAFETY: a part of the same block.
    AU_UNSAFE u32 *m_index = nullptr;
    size_type m_capacity = 0;    // n_slots, power-of-two multiple of 16 (or zero)
    size_type m_groups_mask = 0; // n_groups - 1
    size_type m_tombstones = 0;
    u64 m_seed = 0;

    AUXID_NO_UNIQUE_ADDRESS Hasher m_hasher{};
    AUXID_NO_UNIQUE_ADDRESS KeyEq m_eq{};
    AUXID_NO_UNIQUE_ADDRESS KeyOf m_key_of{};

public:
    HashTable() noexcept
      requires std::default_initializable<AllocatorT>
        : m_seed(detail::random_seed_64())
    {
    }

    explicit HashTable(size_type cap)
      requires std::default_initializable<AllocatorT>
        : m_seed(detail::random_seed_64())
    {
      if (cap > 0)
        reserve(cap);
    }

    HashTable(size_type cap, u64 seed)
      requires std::default_initializable<AllocatorT>
        : m_seed(seed)
    {
      if (cap > 0)
        reserve(cap);
    }

    explicit HashTable(AllocatorT alloc) noexcept : m_entries(std::move(alloc)), m_seed(detail::random_seed_64())
    {
    }

    HashTable(size_type cap, AllocatorT alloc) : m_entries(std::move(alloc)), m_seed(detail::random_seed_64())
    {
      if (cap > 0)
        reserve(cap);
    }

    // The entry vector owns the allocator; the control/index buffer is
    // allocated and freed through a copy of it, so copies and moves of the
    // table carry one allocator for both.
    [[nodiscard]] auto get_allocator() const noexcept -> const AllocatorT &
    {
      return m_entries.get_allocator();
    }

    ~HashTable()
    {
      free_buffer();
    }

    HashTable(const HashTable &other)
        : m_entries(other.m_entries), m_seed(other.m_seed), m_hasher(other.m_hasher), m_eq(other.m_eq),
          m_key_of(other.m_key_of)
    {
      if (other.m_capacity > 0)
      {
        allocate_buffer(other.m_capacity);
        // SAFETY: both tables have the same capacity, and these are their control and index arrays.
        AU_UNSAFE
        {
          compiler::memcpy(m_ctrl, other.m_ctrl, other.m_capacity);
          compiler::memcpy(m_index, other.m_index, other.m_capacity * sizeof(u32));
        }
        m_tombstones = other.m_tombstones;
      }
    }

    auto operator=(const HashTable &other) -> HashTable &
    {
      if (this == &other)
        return *this;

      // Reuse the buffers when the allocator is shared and the index is large
      // enough. Only for entries that own nothing: otherwise `other` could live
      // inside one of the entries this table is about to destroy.
      if constexpr (std::is_trivially_destructible_v<Entry>)
      {
        if (m_capacity >= other.m_capacity && memory::same_allocator(get_allocator(), other.get_allocator()))
        {
          m_entries = other.m_entries;
          m_seed = other.m_seed;
          m_hasher = other.m_hasher;
          m_eq = other.m_eq;
          m_key_of = other.m_key_of;
          drop_deleted_in_place();
          return *this;
        }
      }

      HashTable tmp(other);
      *this = std::move(tmp);
      return *this;
    }

    HashTable(HashTable &&other) noexcept
        : m_entries(std::move(other.m_entries)), m_ctrl(other.m_ctrl), m_index(other.m_index),
          m_capacity(other.m_capacity), m_groups_mask(other.m_groups_mask), m_tombstones(other.m_tombstones),
          m_seed(other.m_seed), m_hasher(std::move(other.m_hasher)), m_eq(std::move(other.m_eq)),
          m_key_of(std::move(other.m_key_of))
    {
      other.m_ctrl = nullptr;
      other.m_index = nullptr;
      other.m_capacity = 0;
      other.m_groups_mask = 0;
      other.m_tombstones = 0;
    }

    auto operator=(HashTable &&other) noexcept -> HashTable &
    {
      if (this != &other)
      {
        free_buffer();
        m_entries = std::move(other.m_entries);
        m_ctrl = other.m_ctrl;
        m_index = other.m_index;
        m_capacity = other.m_capacity;
        m_groups_mask = other.m_groups_mask;
        m_tombstones = other.m_tombstones;
        m_seed = other.m_seed;
        m_hasher = std::move(other.m_hasher);
        m_eq = std::move(other.m_eq);
        m_key_of = std::move(other.m_key_of);
        other.m_ctrl = nullptr;
        other.m_index = nullptr;
        other.m_capacity = 0;
        other.m_groups_mask = 0;
        other.m_tombstones = 0;
      }
      return *this;
    }

    auto reserve_at_least(size_type new_cap) -> void
    {
      if (new_cap == 0)
        return;

      if (new_cap > static_cast<size_type>(-1) / 16)
        panic("HashMap: too many entries");
      const size_type needed_slots = (new_cap * 8 + 6) / 7;
      size_type new_slots = kGroupWidth;
      while (new_slots < needed_slots)
        new_slots <<= 1;
      if (new_slots <= m_capacity)
        return;
      m_entries.reserve(new_cap);
      rehash_to(new_slots);
    }

    auto reserve_exact(size_type new_cap) -> void
    {
      reserve_at_least(new_cap);
    }

    auto reserve(size_type new_cap) -> void
    {
      reserve_at_least(new_cap);
    }

    // Room for new_cap entries. Until there are that many, inserting needs no memory, unless something is erased.
    [[nodiscard]] auto try_reserve(size_type new_cap) -> Result<void>
      requires memory::FallibleAllocator<AllocatorT>
    {
      if (new_cap <= m_entries.size())
        return {};
      // Entries are counted with 32 bits.
      if (new_cap >= INDEX_INVALID)
        return fail(Error::out_of_memory());
      AU_TRY_DISCARD(m_entries.try_reserve(new_cap));

      size_type slots = kGroupWidth;
      while (max_load_for(slots) < new_cap)
      {
        if (slots > static_cast<size_type>(-1) / 2)
          return fail(Error::out_of_memory());
        slots <<= 1;
      }
      if (slots > m_capacity)
      {
        // SAFETY: slots is a power of two and at least one group.
        AU_UNSAFE const bool replaced = try_replace_buffer(slots);
        if (!replaced)
          return fail(Error::out_of_memory());
        place_all();
      }
      else if (new_cap + m_tombstones > max_load_for(m_capacity))
      {
        // Erased entries still take slots. Without this, the table would grow although there is room.
        drop_deleted_in_place();
      }
      return {};
    }

    // True if the entry is new.
    [[nodiscard]] auto try_insert_entry(Entry entry) -> Result<bool>
      requires memory::FallibleAllocator<AllocatorT>
    {
      if (contains(m_key_of(entry)))
        return false;
      if (m_entries.size() == m_entries.capacity() || !has_room_for_one())
        AU_TRY_DISCARD(try_grow());
      insert_unique(std::move(entry));
      return true;
    }

    auto clear() -> void
    {
      m_entries.clear();
      // SAFETY: m_ctrl is null or an array of m_capacity control bytes.
      AU_UNSAFE if (m_ctrl) compiler::memset(m_ctrl, swiss::kEmpty, m_capacity);
      m_tombstones = 0;
    }

    auto try_insert(Entry &&entry) -> bool
    {
      if (contains(m_key_of(entry)))
        return false;
      insert_unique(std::move(entry));
      return true;
    }

    // Only for a map, where an entry has a key and a value.
    auto insert_or_assign(Entry &&entry) -> bool
    {
      if (Entry *old = find_entry(m_key_of(entry)))
      {
        // SAFETY: an entry of this table, which nothing changed since.
        AU_UNSAFE old->second = std::move(entry.second);
        return false;
      }
      insert_unique(std::move(entry));
      return true;
    }

    auto try_insert(const Entry &entry) -> bool
    {
      Entry copy = entry;
      return try_insert(std::move(copy));
    }

    template<class Factory> auto find_or_emplace(const Key &key, Factory &&factory) -> Entry &
    {
      ensure_growth_room();
      return find_or_emplace_locked(key, std::forward<Factory>(factory));
    }

    [[nodiscard]] auto find_entry(const Key &key) -> Entry *
    {
      return find_entry_impl(key);
    }

    [[nodiscard]] auto find_entry(const Key &key) const -> const Entry *
    {
      return find_entry_impl(key);
    }

    template<class K2>
      requires TransparentLookup<Hasher, KeyEq, Key, K2>
    [[nodiscard]] auto find_entry(AU_NULL_TERMINATED const K2 &key) -> Entry *
    {
      return find_entry_impl(key);
    }

    template<class K2>
      requires TransparentLookup<Hasher, KeyEq, Key, K2>
    [[nodiscard]] auto find_entry(AU_NULL_TERMINATED const K2 &key) const -> const Entry *
    {
      return find_entry_impl(key);
    }

    [[nodiscard]] auto contains(const Key &key) const -> bool
    {
      return find_entry(key) != nullptr;
    }

    template<class K2>
      requires TransparentLookup<Hasher, KeyEq, Key, K2>
    [[nodiscard]] auto contains(AU_NULL_TERMINATED const K2 &key) const -> bool
    {
      return find_entry(key) != nullptr;
    }

    auto erase(const Key &key) -> bool
    {
      return erase_impl(key);
    }

    template<class K2>
      requires TransparentLookup<Hasher, KeyEq, Key, K2>
    auto erase(AU_NULL_TERMINATED const K2 &key) -> bool
    {
      return erase_impl(key);
    }

    [[nodiscard]] auto begin() noexcept -> iterator
    {
      return m_entries.begin();
    }

    [[nodiscard]] auto end() noexcept -> iterator
    {
      // SAFETY: the end of what begin() starts.
      AU_UNSAFE return m_entries.end();
    }

    [[nodiscard]] auto begin() const noexcept -> const_iterator
    {
      return m_entries.begin();
    }

    [[nodiscard]] auto end() const noexcept -> const_iterator
    {
      // SAFETY: the end of what begin() starts.
      AU_UNSAFE return m_entries.end();
    }

    [[nodiscard]] auto cbegin() const noexcept -> const_iterator
    {
      return begin();
    }

    [[nodiscard]] auto cend() const noexcept -> const_iterator
    {
      return end();
    }

    // SAFETY: only wraps the iterator.
    AU_UNSAFE [[nodiscard]] auto rbegin() noexcept -> reverse_iterator
    {
      return reverse_iterator(end());
    }

    // SAFETY: only wraps the iterator.
    AU_UNSAFE [[nodiscard]] auto rend() noexcept -> reverse_iterator
    {
      return reverse_iterator(begin());
    }

    // SAFETY: only wraps the iterator.
    AU_UNSAFE [[nodiscard]] auto rbegin() const noexcept -> const_reverse_iterator
    {
      return const_reverse_iterator(end());
    }

    // SAFETY: only wraps the iterator.
    AU_UNSAFE [[nodiscard]] auto rend() const noexcept -> const_reverse_iterator
    {
      return const_reverse_iterator(begin());
    }

    // SAFETY: only wraps the iterator.
    AU_UNSAFE [[nodiscard]] auto crbegin() const noexcept -> const_reverse_iterator
    {
      return rbegin();
    }

    // SAFETY: only wraps the iterator.
    AU_UNSAFE [[nodiscard]] auto crend() const noexcept -> const_reverse_iterator
    {
      return rend();
    }

    [[nodiscard]] auto size() const noexcept -> size_type
    {
      return m_entries.size();
    }

    [[nodiscard]] auto empty() const noexcept -> bool
    {
      return m_entries.empty();
    }

    [[nodiscard]] auto seed() const noexcept -> u64
    {
      return m_seed;
    }

    [[nodiscard]] auto capacity_slots() const noexcept -> size_type
    {
      return m_capacity;
    }

    [[nodiscard]] auto tombstones() const noexcept -> size_type
    {
      return m_tombstones;
    }

private:
    template<class K> [[nodiscard]] auto hash_key(AU_NULL_TERMINATED const K &key) const noexcept -> u64
    {
      if constexpr (SeedableHasher<Hasher, K>)
        return m_hasher(key, m_seed);
      else
        return detail::wymix(m_hasher(key), m_seed ^ 0xBF58476D1CE4E5B9ULL);
    }

    [[nodiscard]] static auto max_load_for(size_type n_slots) noexcept -> size_type
    {
      return n_slots - (n_slots / 8);
    }

    [[nodiscard]] auto has_room_for_one() const noexcept -> bool
    {
      if (m_capacity == 0)
        return false;
      return (m_entries.size() + m_tombstones) < max_load_for(m_capacity);
    }

    auto ensure_growth_room() -> void
    {
      if (has_room_for_one())
        return;
      if (m_capacity == 0)
      {
        rehash_to(kGroupWidth);
        return;
      }
      if (m_entries.size() * 2 <= m_capacity)
        drop_deleted_in_place();
      else
        rehash_to(m_capacity * 2);
    }

    // Room for one more entry. Doubles if it can, because dropping erased entries again and again is slow in a table
    // that is almost full.
    [[nodiscard]] auto try_grow() -> Result<void>
    {
      const size_type wanted = m_entries.size() + 1;
      const bool mostly_erased = wanted * 2 <= m_capacity;
      if (!has_room_for_one() && !mostly_erased && m_capacity != 0)
      {
        if (try_reserve(max_load_for(m_capacity) + 1).is_ok())
          return {};
      }
      return try_reserve(wanted);
    }

    // Control bytes, then indices.
    [[nodiscard]] static constexpr auto buffer_size(size_type n_slots) noexcept -> size_type
    {
      return n_slots * sizeof(ctrl_t) + n_slots * sizeof(u32);
    }

    // SAFETY: it only returns the block. Nobody reads it before init_ctrl and the index loops have written to it.
    AU_UNSAFE [[nodiscard]] auto try_buffer(size_type n_slots) const -> void *
    {
      if (n_slots > static_cast<size_type>(-1) / 2 / buffer_size(1))
        return nullptr;
      // SAFETY: handles to one allocator may be copied, and free nothing themselves.
      AU_UNSAFE AllocatorT alloc = m_entries.get_allocator();
      return alloc.try_alloc(buffer_size(n_slots), kCtrlAlign);
    }

    // SAFETY: the new block has the size for this number of slots, and handles to one allocator may be copied.
    AU_UNSAFE auto allocate_buffer(size_type n_slots) -> void
    {
      if (n_slots > static_cast<size_type>(-1) / 2 / buffer_size(1))
        panic("HashMap: too many entries");
      AllocatorT alloc = m_entries.get_allocator();
      void *raw = alloc.alloc(buffer_size(n_slots), kCtrlAlign);
      use_buffer(raw, n_slots);
    }

    // False if there is no memory for it, and then the old buffer stays.
    // SAFETY: the new block does not lie in the old one, which nobody uses any more when it is freed.
    AU_UNSAFE [[nodiscard]] auto try_replace_buffer(size_type n_slots) -> bool
    {
      void *raw = try_buffer(n_slots);
      if (raw == nullptr)
        return false;
      free_buffer();
      use_buffer(raw, n_slots);
      return true;
    }

    // SAFETY: raw is a new block of buffer_size(n_slots) bytes from the allocator, and the table has no buffer.
    AU_UNSAFE auto use_buffer(void *raw, size_type n_slots) -> void
    {
      const size_type ctrl_bytes = n_slots * sizeof(ctrl_t);
      // SAFETY: the block starts with the control bytes, and any address is aligned for them.
      AU_UNSAFE m_ctrl = static_cast<ctrl_t *>(raw);
      // SAFETY: the index array follows, which is aligned because n_slots is a multiple of 16.
      AU_UNSAFE m_index = reinterpret_cast<u32 *>(static_cast<u8 *>(raw) + ctrl_bytes);
      // SAFETY: m_ctrl points at ctrl_bytes bytes.
      AU_UNSAFE compiler::memset(m_ctrl, swiss::kEmpty, ctrl_bytes);
      m_capacity = n_slots;
      m_groups_mask = (n_slots / kGroupWidth) - 1;
      m_tombstones = 0;
    }

    auto free_buffer() noexcept -> void
    {
      if (!m_ctrl)
        return;
      // SAFETY: handles to one allocator may be copied, and free nothing themselves.
      AU_UNSAFE AllocatorT alloc = m_entries.get_allocator();
      // SAFETY: m_ctrl came from this allocator with this size, and is cleared below.
      AU_UNSAFE alloc.free(m_ctrl, buffer_size(m_capacity), kCtrlAlign);
      m_ctrl = nullptr;
      m_index = nullptr;
      m_capacity = 0;
      m_groups_mask = 0;
      m_tombstones = 0;
    }

    auto rehash_to(size_type new_n_slots) -> void
    {
      free_buffer();
      allocate_buffer(new_n_slots);
      place_all();
    }

    auto drop_deleted_in_place() -> void
    {
      if (m_capacity == 0)
        return;
      // SAFETY: m_ctrl points at m_capacity control bytes.
      AU_UNSAFE compiler::memset(m_ctrl, swiss::kEmpty, m_capacity);
      m_tombstones = 0;
      place_all();
    }

    auto place_all() -> void
    {
      for (u32 i = 0; i < static_cast<u32>(m_entries.size()); ++i)
        place_unique(i);
    }

    auto place_unique(u32 entry_idx) noexcept -> void
    {
      const auto &key = m_key_of(std::as_const(m_entries)[entry_idx]);
      const u64 h = hash_key(key);
      const u8 h2v = swiss::h2(h);
      swiss::ProbeSeq seq(h, m_groups_mask);
      for (;;)
      {
        // SAFETY: seq.offset() is a multiple of the group width below m_capacity, so the group is inside m_ctrl.
        AU_UNSAFE const swiss::Group g(m_ctrl + seq.offset());
        if (auto ed = g.match_empty_or_deleted(); ed.any())
        {
          const size_type slot = seq.offset() + ed.lowest();
          // SAFETY: slot is inside the group, so it is below m_capacity.
          AU_UNSAFE
          {
            m_ctrl[slot] = static_cast<ctrl_t>(h2v);
            m_index[slot] = entry_idx;
          }
          return;
        }
        seq.next();
      }
    }

    auto insert_unique(Entry &&entry) -> void
    {
      ensure_growth_room();
      const u32 entry_idx = static_cast<u32>(m_entries.size());
      m_entries.push(std::move(entry));
      place_unique(entry_idx);
    }

    template<class Factory> auto find_or_emplace_locked(const Key &key, Factory &&factory) -> Entry &
    {
      const u64 h = hash_key(key);
      const u8 h2v = swiss::h2(h);
      swiss::ProbeSeq seq(h, m_groups_mask);
      constexpr size_type kNoSlot = static_cast<size_type>(-1);
      size_type tombstone_slot = kNoSlot;

      for (size_type i = 0; i <= m_groups_mask; ++i)
      {
        // SAFETY: seq.offset() is a multiple of the group width below m_capacity, so the group is inside m_ctrl.
        AU_UNSAFE const swiss::Group g(m_ctrl + seq.offset());

        for (auto m = g.match(h2v); m.any(); m.clear_lowest())
        {
          const u32 bit = m.lowest();
          // SAFETY: bit is inside the group, so the slot is below m_capacity.
          AU_UNSAFE const u32 entry_idx = m_index[seq.offset() + bit];
          // SAFETY: m_index only holds indices of entries.
          AU_UNSAFE Entry &entry = m_entries.get_unchecked(entry_idx);
          if AU_LIKELY (m_eq(m_key_of(entry), key))
            return entry;
        }

        if (tombstone_slot == kNoSlot)
        {
          if (auto ed = g.match_empty_or_deleted(); ed.any())
          {
            const size_type slot = seq.offset() + ed.lowest();
            // SAFETY: slot is inside the group, so it is below m_capacity.
            AU_UNSAFE if (m_ctrl[slot] == swiss::kDeleted) tombstone_slot = slot;
          }
        }

        if (auto e = g.match_empty(); e.any())
        {
          const size_type empty_slot = seq.offset() + e.lowest();
          const bool reuse_tomb = (tombstone_slot != kNoSlot);
          const size_type place = reuse_tomb ? tombstone_slot : empty_slot;

          const u32 entry_idx = static_cast<u32>(m_entries.size());
          m_entries.push(static_cast<Factory &&>(factory)());
          // SAFETY: place is a slot found in a group above, so it is below m_capacity.
          AU_UNSAFE
          {
            m_ctrl[place] = static_cast<ctrl_t>(h2v);
            m_index[place] = entry_idx;
          }
          if (reuse_tomb)
            --m_tombstones;
          return m_entries[entry_idx];
        }

        seq.next();
      }
      panic("HashTable::find_or_emplace: probe sequence exhausted");
    }

    template<class K> [[nodiscard]] auto find_entry_impl(AU_NULL_TERMINATED const K &key) const -> Entry *
    {
      if (m_capacity == 0)
        return nullptr;
      const u64 h = hash_key(key);
      const u8 h2v = swiss::h2(h);
      swiss::ProbeSeq seq(h, m_groups_mask);

      for (size_type i = 0; i <= m_groups_mask; ++i)
      {
        // SAFETY: seq.offset() is a multiple of the group width below m_capacity, so the group is inside m_ctrl.
        AU_UNSAFE const swiss::Group g(m_ctrl + seq.offset());
        for (auto m = g.match(h2v); m.any(); m.clear_lowest())
        {
          const u32 bit = m.lowest();
          // SAFETY: bit is inside the group, so the slot is below m_capacity.
          AU_UNSAFE const u32 entry_idx = m_index[seq.offset() + bit];
          // SAFETY: m_index only holds indices of entries.
          AU_UNSAFE const Entry &entry = m_entries.get_unchecked(entry_idx);
          if AU_LIKELY (m_eq(m_key_of(entry), key))
          {
            // SAFETY: the callers that are const only hand out a pointer to const.
            AU_UNSAFE return const_cast<Entry *>(&entry);
          }
        }
        if (g.match_empty().any())
          return nullptr;
        seq.next();
      }
      return nullptr;
    }

    template<class K> auto erase_impl(AU_NULL_TERMINATED const K &key) -> bool
    {
      if (m_capacity == 0)
        return false;
      const u64 h = hash_key(key);
      const u8 h2v = swiss::h2(h);
      swiss::ProbeSeq seq(h, m_groups_mask);

      for (size_type i = 0; i <= m_groups_mask; ++i)
      {
        // SAFETY: seq.offset() is a multiple of the group width below m_capacity, so the group is inside m_ctrl.
        AU_UNSAFE const swiss::Group g(m_ctrl + seq.offset());
        for (auto m = g.match(h2v); m.any(); m.clear_lowest())
        {
          const u32 bit = m.lowest();
          const size_type slot = seq.offset() + bit;
          // SAFETY: slot is inside the group, so it is below m_capacity.
          AU_UNSAFE const u32 entry_idx = m_index[slot];
          if (m_eq(m_key_of(m_entries[entry_idx]), key))
          {
            // SAFETY: slot is inside the group, so it is below m_capacity.
            AU_UNSAFE m_ctrl[slot] = swiss::kDeleted;
            ++m_tombstones;

            const u32 last_idx = static_cast<u32>(m_entries.size() - 1);
            if (entry_idx != last_idx)
            {
              // SAFETY: both are below size() and differ, and the moved-from last entry is popped below.
              AU_UNSAFE m_entries[entry_idx] = std::move(m_entries[last_idx]);
              // SAFETY: relocate_index changes m_index, not the entry or the functions that read it.
              AU_UNSAFE relocate_index(m_key_of(m_entries[entry_idx]), last_idx, entry_idx);
            }
            m_entries.pop();
            return true;
          }
        }
        if (g.match_empty().any())
          return false;
        seq.next();
      }
      return false;
    }

    template<class K> auto relocate_index(AU_NULL_TERMINATED const K &key, u32 old_idx, u32 new_idx) noexcept -> void
    {
      const u64 h = hash_key(key);
      const u8 h2v = swiss::h2(h);
      swiss::ProbeSeq seq(h, m_groups_mask);
      for (;;)
      {
        // SAFETY: seq.offset() is a multiple of the group width below m_capacity, so the group is inside m_ctrl.
        AU_UNSAFE const swiss::Group g(m_ctrl + seq.offset());
        for (auto m = g.match(h2v); m.any(); m.clear_lowest())
        {
          const u32 bit = m.lowest();
          const size_type slot = seq.offset() + bit;
          // SAFETY: slot is inside the group, so it is below m_capacity.
          AU_UNSAFE if (m_index[slot] == old_idx)
          {
            m_index[slot] = new_idx;
            return;
          }
        }
        seq.next();
      }
    }
  };
} // namespace au::containers

export namespace au::containers
{
  template<typename K, typename V, typename Hasher = Hash<K>, typename KeyEq = EqualTo<K>,
           typename AllocatorT = memory::HeapAllocator>
    requires memory::AllocatorHandle<AllocatorT>
  class AU_SEND("owns its elements", send) AU_SYNC("const functions only read", sync) HashMap
  {
public:
    using value_type = Pair<K, V>;
    using key_type = K;
    using mapped_type = V;
    using size_type = usize;
    using difference_type = isize;
    using reference = value_type &;
    using const_reference = const value_type &;
    using pointer = value_type *;
    using const_pointer = const value_type *;
    using iterator = value_type *;
    using const_iterator = const value_type *;
    using reverse_iterator = std::reverse_iterator<iterator>;
    using const_reverse_iterator = std::reverse_iterator<const_iterator>;

private:
    using Table = HashTable<value_type, K, PairFirstKeyOf, Hasher, KeyEq, AllocatorT>;
    Table m_table;

public:
    HashMap()
      requires std::default_initializable<AllocatorT>
    = default;

    explicit HashMap(size_type cap)
      requires std::default_initializable<AllocatorT>
        : m_table(cap)
    {
    }

    HashMap(size_type cap, u64 seed)
      requires std::default_initializable<AllocatorT>
        : m_table(cap, seed)
    {
    }

    explicit HashMap(AllocatorT alloc) noexcept : m_table(std::move(alloc))
    {
    }

    HashMap(size_type cap, AllocatorT alloc) : m_table(cap, std::move(alloc))
    {
    }

    [[nodiscard]] auto get_allocator() const noexcept -> const AllocatorT &
    {
      return m_table.get_allocator();
    }

    [[nodiscard]] auto seed() const noexcept -> u64
    {
      return m_table.seed();
    }

    auto reserve_at_least(size_type new_cap) -> void
    {
      m_table.reserve_at_least(new_cap);
    }

    auto reserve_exact(size_type new_cap) -> void
    {
      m_table.reserve_exact(new_cap);
    }

    auto reserve(size_type new_cap) -> void
    {
      m_table.reserve(new_cap);
    }

    // Room for new_cap entries. Until there are that many, inserting needs no memory, unless something is erased.
    // An error means that there is not enough memory. The contents are unchanged then.
    [[nodiscard]] auto try_reserve(size_type new_cap) -> Result<void>
      requires memory::FallibleAllocator<AllocatorT>
    {
      return m_table.try_reserve(new_cap);
    }

    // Like insert_if_absent(), and an error if there is not enough memory. The contents are unchanged then.
    [[nodiscard]] auto try_insert_if_absent(K key, V val) -> Result<bool>
      requires memory::FallibleAllocator<AllocatorT>
    {
      return m_table.try_insert_entry(value_type{std::move(key), std::move(val)});
    }

    auto clear() -> void
    {
      m_table.clear();
    }

    auto operator[](const K &key) -> V &
    {
      return m_table.find_or_emplace(key, [&key]() { return value_type{key, V{}}; }).second;
    }

    // Adds an entry, or gives the one with this key a new value. True if the entry is new.
    auto insert_or_assign(const K &key, V val) -> bool
    {
      return m_table.insert_or_assign(value_type{key, std::move(val)});
    }

    // Adds an entry, and returns true. If the key is there already, it keeps its value, and the result is false.
    auto insert_if_absent(const K &key, V val) -> bool
    {
      return m_table.try_insert(value_type{key, std::move(val)});
    }

    // Other languages disagree about what it does with a key that is there.
    template<typename... Args> auto insert(Args &&...) -> bool
    {
      static_assert(sizeof...(Args) == 0 && sizeof...(Args) == 1,
                    "HashMap has no insert(). insert_or_assign() replaces the value of a key that is there, and "
                    "insert_if_absent() keeps it");
      return false;
    }

    [[nodiscard]] auto find(const K &key) -> V *
    {
      auto *entry = m_table.find_entry(key);
      // SAFETY: find_entry returns null or an entry of the table.
      AU_UNSAFE return entry ? &entry->second : nullptr;
    }

    [[nodiscard]] auto find(const K &key) const -> const V *
    {
      auto *entry = m_table.find_entry(key);
      // SAFETY: find_entry returns null or an entry of the table.
      AU_UNSAFE return entry ? &entry->second : nullptr;
    }

    template<class K2>
      requires TransparentLookup<Hasher, KeyEq, K, K2>
    [[nodiscard]] auto find(AU_NULL_TERMINATED const K2 &key) -> V *
    {
      auto *entry = m_table.find_entry(key);
      // SAFETY: find_entry returns null or an entry of the table.
      AU_UNSAFE return entry ? &entry->second : nullptr;
    }

    template<class K2>
      requires TransparentLookup<Hasher, KeyEq, K, K2>
    [[nodiscard]] auto find(AU_NULL_TERMINATED const K2 &key) const -> const V *
    {
      auto *entry = m_table.find_entry(key);
      // SAFETY: find_entry returns null or an entry of the table.
      AU_UNSAFE return entry ? &entry->second : nullptr;
    }

    // Like find(), for Strict code: empty if there is no such key.
    [[nodiscard]] auto get(const K &key) const -> Option<Ref<V>>
    {
      auto *entry = m_table.find_entry(key);
      if (entry == nullptr)
        return nullopt;
      // SAFETY: find_entry returns null or an entry of the table.
      AU_UNSAFE return Ref<V>(entry->second);
    }

    [[nodiscard]] auto get_mut(const K &key) -> Option<MutRef<V>>
    {
      auto *entry = m_table.find_entry(key);
      if (entry == nullptr)
        return nullopt;
      // SAFETY: find_entry returns null or an entry of the table.
      AU_UNSAFE return MutRef<V>(entry->second);
    }

    template<class K2>
      requires TransparentLookup<Hasher, KeyEq, K, K2>
    [[nodiscard]] auto get(AU_NULL_TERMINATED const K2 &key) const -> Option<Ref<V>>
    {
      auto *entry = m_table.find_entry(key);
      if (entry == nullptr)
        return nullopt;
      // SAFETY: find_entry returns null or an entry of the table.
      AU_UNSAFE return Ref<V>(entry->second);
    }

    template<class K2>
      requires TransparentLookup<Hasher, KeyEq, K, K2>
    [[nodiscard]] auto get_mut(AU_NULL_TERMINATED const K2 &key) -> Option<MutRef<V>>
    {
      auto *entry = m_table.find_entry(key);
      if (entry == nullptr)
        return nullopt;
      // SAFETY: find_entry returns null or an entry of the table.
      AU_UNSAFE return MutRef<V>(entry->second);
    }

    [[nodiscard]] auto contains(const K &key) const -> bool
    {
      return m_table.contains(key);
    }

    template<class K2>
      requires TransparentLookup<Hasher, KeyEq, K, K2>
    [[nodiscard]] auto contains(AU_NULL_TERMINATED const K2 &key) const -> bool
    {
      return m_table.contains(key);
    }

    auto erase(const K &key) -> bool
    {
      return m_table.erase(key);
    }

    template<class K2>
      requires TransparentLookup<Hasher, KeyEq, K, K2>
    auto erase(AU_NULL_TERMINATED const K2 &key) -> bool
    {
      return m_table.erase(key);
    }

    [[nodiscard]] auto begin() noexcept -> iterator
    {
      return m_table.begin();
    }

    [[nodiscard]] auto end() noexcept -> iterator
    {
      // SAFETY: the end of what begin() starts.
      AU_UNSAFE return m_table.end();
    }

    [[nodiscard]] auto begin() const noexcept -> const_iterator
    {
      return m_table.begin();
    }

    [[nodiscard]] auto end() const noexcept -> const_iterator
    {
      // SAFETY: the end of what begin() starts.
      AU_UNSAFE return m_table.end();
    }

    [[nodiscard]] auto cbegin() const noexcept -> const_iterator
    {
      return m_table.cbegin();
    }

    [[nodiscard]] auto cend() const noexcept -> const_iterator
    {
      return m_table.cend();
    }

    // SAFETY: only wraps the iterator.
    AU_UNSAFE [[nodiscard]] auto rbegin() noexcept -> reverse_iterator
    {
      return m_table.rbegin();
    }

    // SAFETY: only wraps the iterator.
    AU_UNSAFE [[nodiscard]] auto rend() noexcept -> reverse_iterator
    {
      return m_table.rend();
    }

    // SAFETY: only wraps the iterator.
    AU_UNSAFE [[nodiscard]] auto rbegin() const noexcept -> const_reverse_iterator
    {
      return m_table.rbegin();
    }

    // SAFETY: only wraps the iterator.
    AU_UNSAFE [[nodiscard]] auto rend() const noexcept -> const_reverse_iterator
    {
      return m_table.rend();
    }

    // SAFETY: only wraps the iterator.
    AU_UNSAFE [[nodiscard]] auto crbegin() const noexcept -> const_reverse_iterator
    {
      return m_table.crbegin();
    }

    // SAFETY: only wraps the iterator.
    AU_UNSAFE [[nodiscard]] auto crend() const noexcept -> const_reverse_iterator
    {
      return m_table.crend();
    }

    [[nodiscard]] auto size() const noexcept -> size_type
    {
      return m_table.size();
    }

    [[nodiscard]] auto empty() const noexcept -> bool
    {
      return m_table.empty();
    }
  };

  template<typename K, typename Hasher = Hash<K>, typename KeyEq = EqualTo<K>,
           typename AllocatorT = memory::HeapAllocator>
    requires memory::AllocatorHandle<AllocatorT>
  class AU_SEND("owns its elements", send) AU_SYNC("const functions only read", sync) HashSet
  {
public:
    using value_type = K;
    using key_type = K;
    using size_type = usize;
    using difference_type = isize;
    using reference = value_type &;
    using const_reference = const value_type &;
    using pointer = value_type *;
    using const_pointer = const value_type *;
    using iterator = value_type *;
    using const_iterator = const value_type *;
    using reverse_iterator = std::reverse_iterator<iterator>;
    using const_reverse_iterator = std::reverse_iterator<const_iterator>;

private:
    using Table = HashTable<K, K, IdentityKeyOf, Hasher, KeyEq, AllocatorT>;
    Table m_table;

public:
    HashSet()
      requires std::default_initializable<AllocatorT>
    = default;

    explicit HashSet(size_type cap)
      requires std::default_initializable<AllocatorT>
        : m_table(cap)
    {
    }

    HashSet(size_type cap, u64 seed)
      requires std::default_initializable<AllocatorT>
        : m_table(cap, seed)
    {
    }

    explicit HashSet(AllocatorT alloc) noexcept : m_table(std::move(alloc))
    {
    }

    HashSet(size_type cap, AllocatorT alloc) : m_table(cap, std::move(alloc))
    {
    }

    [[nodiscard]] auto get_allocator() const noexcept -> const AllocatorT &
    {
      return m_table.get_allocator();
    }

    [[nodiscard]] auto seed() const noexcept -> u64
    {
      return m_table.seed();
    }

    auto reserve_at_least(size_type new_cap) -> void
    {
      m_table.reserve_at_least(new_cap);
    }

    auto reserve_exact(size_type new_cap) -> void
    {
      m_table.reserve_exact(new_cap);
    }

    auto reserve(size_type new_cap) -> void
    {
      m_table.reserve(new_cap);
    }

    // Room for new_cap entries. Until there are that many, inserting needs no memory, unless something is erased.
    // An error means that there is not enough memory. The contents are unchanged then.
    [[nodiscard]] auto try_reserve(size_type new_cap) -> Result<void>
      requires memory::FallibleAllocator<AllocatorT>
    {
      return m_table.try_reserve(new_cap);
    }

    // Like insert(), and an error if there is not enough memory. The contents are unchanged then.
    [[nodiscard]] auto try_insert(K key) -> Result<bool>
      requires memory::FallibleAllocator<AllocatorT>
    {
      return m_table.try_insert_entry(std::move(key));
    }

    auto clear() -> void
    {
      m_table.clear();
    }

    auto insert(const K &key) -> bool
    {
      return m_table.try_insert(K{key});
    }

    auto insert(K &&key) -> bool
    {
      return m_table.try_insert(std::move(key));
    }

    [[nodiscard]] auto contains(const K &key) const -> bool
    {
      return m_table.contains(key);
    }

    template<class K2>
      requires TransparentLookup<Hasher, KeyEq, K, K2>
    [[nodiscard]] auto contains(AU_NULL_TERMINATED const K2 &key) const -> bool
    {
      return m_table.contains(key);
    }

    auto erase(const K &key) -> bool
    {
      return m_table.erase(key);
    }

    template<class K2>
      requires TransparentLookup<Hasher, KeyEq, K, K2>
    auto erase(AU_NULL_TERMINATED const K2 &key) -> bool
    {
      return m_table.erase(key);
    }

    [[nodiscard]] auto begin() noexcept -> iterator
    {
      return m_table.begin();
    }

    [[nodiscard]] auto end() noexcept -> iterator
    {
      // SAFETY: the end of what begin() starts.
      AU_UNSAFE return m_table.end();
    }

    [[nodiscard]] auto begin() const noexcept -> const_iterator
    {
      return m_table.begin();
    }

    [[nodiscard]] auto end() const noexcept -> const_iterator
    {
      // SAFETY: the end of what begin() starts.
      AU_UNSAFE return m_table.end();
    }

    [[nodiscard]] auto cbegin() const noexcept -> const_iterator
    {
      return m_table.cbegin();
    }

    [[nodiscard]] auto cend() const noexcept -> const_iterator
    {
      return m_table.cend();
    }

    // SAFETY: only wraps the iterator.
    AU_UNSAFE [[nodiscard]] auto rbegin() noexcept -> reverse_iterator
    {
      return m_table.rbegin();
    }

    // SAFETY: only wraps the iterator.
    AU_UNSAFE [[nodiscard]] auto rend() noexcept -> reverse_iterator
    {
      return m_table.rend();
    }

    // SAFETY: only wraps the iterator.
    AU_UNSAFE [[nodiscard]] auto rbegin() const noexcept -> const_reverse_iterator
    {
      return m_table.rbegin();
    }

    // SAFETY: only wraps the iterator.
    AU_UNSAFE [[nodiscard]] auto rend() const noexcept -> const_reverse_iterator
    {
      return m_table.rend();
    }

    // SAFETY: only wraps the iterator.
    AU_UNSAFE [[nodiscard]] auto crbegin() const noexcept -> const_reverse_iterator
    {
      return m_table.crbegin();
    }

    // SAFETY: only wraps the iterator.
    AU_UNSAFE [[nodiscard]] auto crend() const noexcept -> const_reverse_iterator
    {
      return m_table.crend();
    }

    [[nodiscard]] auto size() const noexcept -> size_type
    {
      return m_table.size();
    }

    [[nodiscard]] auto empty() const noexcept -> bool
    {
      return m_table.empty();
    }
  };
} // namespace au::containers

export namespace au
{
  template<typename K, typename V> using HashMap = containers::HashMap<K, V>;
  template<typename T> using HashSet = containers::HashSet<T>;
} // namespace au

export namespace au::containers
{
  template<typename T, memory::AllocatorHandle AllocatorT = memory::HeapAllocator>
    requires memory::AllocatorHandle<AllocatorT>
  class AU_SEND("owns its elements", send) AU_SYNC("const functions only read", sync) SlotMap
  {
public:
    struct Key
    {
      u32 idx;
      u32 gen;

      [[nodiscard]] constexpr auto operator==(const Key &other) const noexcept -> bool
      {
        return idx == other.idx && gen == other.gen;
      }
    };

    using value_type = T;
    using size_type = u32;
    using difference_type = std::make_signed_t<u32>;
    using reference = T &;
    using const_reference = const T &;
    using pointer = T *;
    using const_pointer = const T *;
    using iterator = T *;
    using const_iterator = const T *;
    using reverse_iterator = std::reverse_iterator<iterator>;
    using const_reverse_iterator = std::reverse_iterator<const_iterator>;

private:
    struct Slot
    {
      u32 generation;
      u32 dense_idx;
    };

    static constexpr u32 FREE_SENTINEL = static_cast<u32>(-1);

    CompactVecBase<Slot, u32, AllocatorT> m_slots;
    CompactVecBase<T, u32, AllocatorT> m_dense;
    CompactVecBase<u32, u32, AllocatorT> m_dense_to_slot;
    u32 m_free_head = FREE_SENTINEL;

public:
    SlotMap()
      requires std::default_initializable<AllocatorT>
    = default;

    // SAFETY: handles to one allocator may be copied, and free nothing themselves.
    AU_UNSAFE explicit SlotMap(AllocatorT alloc) : m_slots(alloc), m_dense(alloc), m_dense_to_slot(std::move(alloc))
    {
    }

    [[nodiscard]] auto get_allocator() const noexcept -> const AllocatorT &
    {
      return m_dense.get_allocator();
    }

    // Room for new_cap values. Until there are that many, inserting needs no memory.
    // An error means that there is not enough memory, and no value or key has changed.
    [[nodiscard]] auto try_reserve(size_type new_cap) -> Result<void>
      requires memory::FallibleAllocator<AllocatorT>
    {
      if (new_cap <= m_dense.size())
        return {};
      // Every slot is in use or free, so one slot for each value is enough.
      AU_TRY_DISCARD(m_slots.try_reserve(new_cap));
      AU_TRY_DISCARD(m_dense_to_slot.try_reserve(new_cap));
      return m_dense.try_reserve(new_cap);
    }

    // Like insert(), and an error if there is not enough memory.
    [[nodiscard]] auto try_insert(T value) -> Result<Key>
      requires memory::FallibleAllocator<AllocatorT>
    {
      if (m_dense.size() == FREE_SENTINEL)
        return fail(Error::out_of_memory());
      AU_TRY_DISCARD(try_reserve(m_dense.size() + 1));
      return insert(std::move(value));
    }

    [[nodiscard]] auto insert(T value) -> Key
    {
      u32 slot_idx = 0;
      if (m_free_head != FREE_SENTINEL)
      {
        slot_idx = m_free_head;
        m_free_head = m_slots[slot_idx].dense_idx;
      }
      else
      {
        slot_idx = static_cast<u32>(m_slots.size());
        m_slots.push_back(Slot{0u, 0u});
      }

      const u32 dense_idx = static_cast<u32>(m_dense.size());
      m_dense.push_back(std::move(value));
      m_dense_to_slot.push_back(slot_idx);

      m_slots[slot_idx].dense_idx = dense_idx;
      return Key{slot_idx, m_slots[slot_idx].generation};
    }

    auto erase(Key k) -> bool
    {
      const u32 dense_idx = index_of(k);
      if (dense_idx == FREE_SENTINEL)
        return false;

      release_slot(k.idx);
      const u32 last_dense_idx = static_cast<u32>(m_dense.size() - 1);

      if (dense_idx != last_dense_idx)
      {
        // SAFETY: both are below size() and differ, and the moved-from last value is popped below.
        AU_UNSAFE m_dense[dense_idx] = std::move(m_dense[last_dense_idx]);
        const u32 moved_slot_idx = m_dense_to_slot[last_dense_idx];
        m_dense_to_slot[dense_idx] = moved_slot_idx;
        m_slots[moved_slot_idx].dense_idx = dense_idx;
      }
      m_dense.pop_back();
      m_dense_to_slot.pop_back();
      return true;
    }

    [[nodiscard]] auto find(Key k) -> T *
    {
      const u32 dense_idx = index_of(k);
      // SAFETY: index_of() only returns an index below size().
      AU_UNSAFE return dense_idx == FREE_SENTINEL ? nullptr : &m_dense.get_unchecked(dense_idx);
    }

    [[nodiscard]] auto find(Key k) const -> const T *
    {
      const u32 dense_idx = index_of(k);
      // SAFETY: index_of() only returns an index below size().
      AU_UNSAFE return dense_idx == FREE_SENTINEL ? nullptr : &m_dense.get_unchecked(dense_idx);
    }

    // Like find(), for Strict code: empty if the key is not valid any more.
    [[nodiscard]] auto get(Key k) const -> Option<Ref<T>>
    {
      const u32 dense_idx = index_of(k);
      if (dense_idx == FREE_SENTINEL)
        return nullopt;
      return Ref<T>(m_dense[dense_idx]);
    }

    [[nodiscard]] auto get_mut(Key k) -> Option<MutRef<T>>
    {
      const u32 dense_idx = index_of(k);
      if (dense_idx == FREE_SENTINEL)
        return nullopt;
      return MutRef<T>(m_dense[dense_idx]);
    }

    [[nodiscard]] auto contains(Key k) const -> bool
    {
      return index_of(k) != FREE_SENTINEL;
    }

    [[nodiscard]] auto size() const noexcept -> size_type
    {
      return static_cast<size_type>(m_dense.size());
    }

    [[nodiscard]] auto empty() const noexcept -> bool
    {
      return m_dense.empty();
    }

    // The slots stay, with their generations, so that a key from before finds nothing.
    auto clear() -> void
    {
      for (u32 i = 0; i < m_dense_to_slot.size(); ++i)
        release_slot(m_dense_to_slot[i]);
      m_dense.clear();
      m_dense_to_slot.clear();
    }

    [[nodiscard]] auto data() noexcept -> T *
    {
      return m_dense.data();
    }

    [[nodiscard]] auto data() const noexcept -> const T *
    {
      return m_dense.data();
    }

    [[nodiscard]] auto begin() noexcept -> iterator
    {
      return m_dense.begin();
    }

    [[nodiscard]] auto end() noexcept -> iterator
    {
      // SAFETY: the end of what begin() starts.
      AU_UNSAFE return m_dense.end();
    }

    [[nodiscard]] auto begin() const noexcept -> const_iterator
    {
      return m_dense.begin();
    }

    [[nodiscard]] auto end() const noexcept -> const_iterator
    {
      // SAFETY: the end of what begin() starts.
      AU_UNSAFE return m_dense.end();
    }

    [[nodiscard]] auto cbegin() const noexcept -> const_iterator
    {
      return m_dense.cbegin();
    }

    [[nodiscard]] auto cend() const noexcept -> const_iterator
    {
      return m_dense.cend();
    }

    // SAFETY: only wraps the iterator.
    AU_UNSAFE [[nodiscard]] auto rbegin() noexcept -> reverse_iterator
    {
      return reverse_iterator(end());
    }

    // SAFETY: only wraps the iterator.
    AU_UNSAFE [[nodiscard]] auto rend() noexcept -> reverse_iterator
    {
      return reverse_iterator(begin());
    }

    // SAFETY: only wraps the iterator.
    AU_UNSAFE [[nodiscard]] auto rbegin() const noexcept -> const_reverse_iterator
    {
      return const_reverse_iterator(end());
    }

    // SAFETY: only wraps the iterator.
    AU_UNSAFE [[nodiscard]] auto rend() const noexcept -> const_reverse_iterator
    {
      return const_reverse_iterator(begin());
    }

    // SAFETY: only wraps the iterator.
    AU_UNSAFE [[nodiscard]] auto crbegin() const noexcept -> const_reverse_iterator
    {
      return rbegin();
    }

    // SAFETY: only wraps the iterator.
    AU_UNSAFE [[nodiscard]] auto crend() const noexcept -> const_reverse_iterator
    {
      return rend();
    }

private:
    // Where the value of this key is, or FREE_SENTINEL. Anybody can make up a key, so a slot that is free now may
    // have its generation too.
    [[nodiscard]] auto index_of(Key k) const -> u32
    {
      if (k.idx >= m_slots.size())
        return FREE_SENTINEL;
      const Slot &slot = m_slots[k.idx];
      const bool live = slot.generation == k.gen && slot.dense_idx < m_dense_to_slot.size() &&
                        m_dense_to_slot[slot.dense_idx] == k.idx;
      return live ? slot.dense_idx : FREE_SENTINEL;
    }

    auto release_slot(u32 slot_idx) -> void
    {
      m_slots[slot_idx].generation += 1;
      m_slots[slot_idx].dense_idx = m_free_head;
      m_free_head = slot_idx;
    }
  };
} // namespace au::containers

export namespace au
{
  template<typename T, memory::AllocatorHandle A = memory::HeapAllocator> using SlotMap = containers::SlotMap<T, A>;
} // namespace au

export namespace au::containers
{
  template<typename T, usize Capacity>
    requires((Capacity != 0) && ((Capacity & (Capacity - 1)) == 0))
  class AU_SEND("owns its elements", send) SpscQueue
  {
public:
    SpscQueue() = default;

    ~SpscQueue()
    {
      T dummy{};
      while (pop(dummy))
      {
      }
    }

    SpscQueue(const SpscQueue &) = delete;
    auto operator=(const SpscQueue &) -> SpscQueue & = delete;

    [[nodiscard]] auto push(T value) -> bool
    {
      const usize write_idx = m_write_pos.load(std::memory_order_relaxed);

      const usize read_idx = m_read_pos.load(std::memory_order_acquire);

      if (write_idx - read_idx == Capacity)
        return false;

      // SAFETY: the slot is inside m_slots, aligned for T, and free: only this producer writes it until the
      // store below.
      AU_UNSAFE T *slot = reinterpret_cast<T *>(&m_slots[(write_idx & K_MASK) * sizeof(T)]);

      // SAFETY: as above.
      AU_UNSAFE new (slot) T(std::move(value));

      m_write_pos.store(write_idx + 1, std::memory_order_release);
      return true;
    }

    [[nodiscard]] auto pop(T &out_value) -> bool
    {
      const usize read_idx = m_read_pos.load(std::memory_order_relaxed);

      const usize write_idx = m_write_pos.load(std::memory_order_acquire);

      if (read_idx == write_idx)
        return false;

      // SAFETY: the slot is inside m_slots and holds a T: the producer's store made it visible, and only this consumer
      // reads it until the store below.
      AU_UNSAFE T *slot = reinterpret_cast<T *>(&m_slots[(read_idx & K_MASK) * sizeof(T)]);

      // SAFETY: as above.
      AU_UNSAFE out_value = std::move(*slot);

      // SAFETY: as above; the value is moved from and destroyed once.
      AU_UNSAFE slot->~T();

      m_read_pos.store(read_idx + 1, std::memory_order_release);
      return true;
    }

private:
    static constexpr usize K_MASK = Capacity - 1;

    alignas(CACHE_LINE_SIZE) std::atomic<usize> m_write_pos{0};
    alignas(CACHE_LINE_SIZE) std::atomic<usize> m_read_pos{0};

    alignas(T) u8 m_slots[Capacity * sizeof(T)];
  };
} // namespace au::containers

export namespace au
{
  // A 128-bit globally unique identifier, laid out exactly like UEFI's EFI_GUID and Windows' GUID:
  // data1, data2 and data3 in the machine's byte order, then eight bytes. A Guid can go to and come
  // from firmware and OS interfaces as it is (std::bit_cast, or a pointer cast to and from theirs).
  //
  // It is an aggregate, so the initializers in UEFI and Windows headers work unchanged:
  //   constexpr Guid LOADED_IMAGE{0x5B1B31A1, 0x9562, 0x11D2, {0x8E, 0x3F, 0x00, 0xA0, 0xC9, 0x69, 0x72, 0x3B}};
  // and so does its text form, through the literal in au::literals:
  //   constexpr Guid LOADED_IMAGE = "5b1b31a1-9562-11d2-8e3f-00a0c969723b"_guid;
  //
  // The text form is 8-4-4-4-12 hex digits, data1 first. Guids compare and order field by field,
  // which is the order of their text forms, and hash out of the box (au::Hash), so they work as
  // HashMap and HashSet keys.
  struct Guid
  {
    u32 data1 = 0;
    u16 data2 = 0;
    u16 data3 = 0;
    u8 data4[8] = {};

    // Characters in the text form, without braces: "xxxxxxxx-xxxx-xxxx-xxxx-xxxxxxxxxxxx".
    static constexpr usize STRING_LENGTH = 36;

    // The all-zero Guid, which also is what Guid{} makes.
    [[nodiscard]] static constexpr auto nil() -> Guid
    {
      return {};
    }

    [[nodiscard]] constexpr auto is_nil() const -> bool
    {
      return *this == Guid{};
    }

    // Reads the text form, in either case, with or without surrounding braces ("{...}", as the
    // Windows registry writes it). Anything else is none.
    [[nodiscard]] static constexpr auto parse(StringView text) -> Option<Guid>
    {
      if (text.size() == STRING_LENGTH + 2 && text[0] == '{' && text[STRING_LENGTH + 1] == '}')
      {
        text = text.substr(1, STRING_LENGTH);
      }
      if (text.size() != STRING_LENGTH)
      {
        return containers::nullopt;
      }

      u8 bytes[16] = {};
      usize pos = 0;
      for (u8 &byte : bytes)
      {
        if (pos == 8 || pos == 13 || pos == 18 || pos == 23)
        {
          if (text[pos] != '-')
          {
            return containers::nullopt;
          }
          ++pos;
        }
        const i32 high = hex_value(text[pos]);
        const i32 low = hex_value(text[pos + 1]);
        if (high < 0 || low < 0)
        {
          return containers::nullopt;
        }
        byte = static_cast<u8>((high << 4) | low);
        pos += 2;
      }
      return from_bytes(bytes);
    }

    // A random Guid: RFC 9562 version 4, 122 random bits. Unique for every practical purpose, but
    // not unguessable, so don't use one as a secret or a token. Hosted, the bits come from a
    // per-thread generator seeded from std::random_device; freestanding, from the kernel's
    // auxid_random_seed().
    [[nodiscard]] static auto generate() -> Guid
    {
      const u64 random[2] = {containers::detail::random_seed_64(), containers::detail::random_seed_64()};
      u8 bytes[16] = {};
      u64 bits = random[0];
      usize pos = 0;
      for (u8 &byte : bytes)
      {
        if (pos++ == 8)
          bits = random[1];
        byte = static_cast<u8>(bits);
        bits >>= 8;
      }
      bytes[6] = static_cast<u8>((bytes[6] & 0x0F) | 0x40); // version 4
      bytes[8] = static_cast<u8>((bytes[8] & 0x3F) | 0x80); // RFC 9562 variant
      return from_bytes(bytes);
    }

    // The 16 bytes in RFC 9562 (network) order, the order the text form spells them: data1, data2
    // and data3 big-endian, then data4. This is how UUIDs travel in files and protocols; a Guid's
    // own memory holds data1 to data3 in the machine's byte order instead.
    [[nodiscard]] static constexpr auto from_bytes(std::span<const u8, 16> bytes) -> Guid
    {
      Guid guid;
      guid.data1 = (static_cast<u32>(bytes[0]) << 24) | (static_cast<u32>(bytes[1]) << 16) |
                   (static_cast<u32>(bytes[2]) << 8) | static_cast<u32>(bytes[3]);
      guid.data2 = static_cast<u16>((bytes[4] << 8) | bytes[5]);
      guid.data3 = static_cast<u16>((bytes[6] << 8) | bytes[7]);
      usize pos = 8;
      for (u8 &byte : guid.data4)
      {
        byte = bytes[pos++];
      }
      return guid;
    }

    constexpr auto to_bytes(std::span<u8, 16> out) const -> void
    {
      out[0] = static_cast<u8>(data1 >> 24);
      out[1] = static_cast<u8>(data1 >> 16);
      out[2] = static_cast<u8>(data1 >> 8);
      out[3] = static_cast<u8>(data1);
      out[4] = static_cast<u8>(data2 >> 8);
      out[5] = static_cast<u8>(data2);
      out[6] = static_cast<u8>(data3 >> 8);
      out[7] = static_cast<u8>(data3);
      usize pos = 8;
      for (const u8 byte : data4)
      {
        out[pos++] = byte;
      }
    }

    // The RFC 9562 version: the high four bits of data3 (4 for generate()'s Guids).
    [[nodiscard]] constexpr auto version() const -> u8
    {
      return static_cast<u8>(data3 >> 12);
    }

    // Writes the text form, lowercase and without braces, with no allocation.
    constexpr auto write_string(std::span<char, STRING_LENGTH> out) const -> void
    {
      constexpr StringView DIGITS("0123456789abcdef");
      u8 bytes[16] = {};
      to_bytes(bytes);
      usize pos = 0;
      for (const u8 byte : bytes)
      {
        if (pos == 8 || pos == 13 || pos == 18 || pos == 23)
        {
          out[pos++] = '-';
        }
        out[pos++] = DIGITS[byte >> 4];
        out[pos++] = DIGITS[byte & 0x0F];
      }
    }

    // The text form, lowercase and without braces. Guids also go straight into a "{}" in
    // String::format and the logger.
    [[nodiscard]] auto to_string() const -> String
    {
      char text[STRING_LENGTH] = {};
      write_string(text);
      // SAFETY: write_string filled all of text.
      AU_UNSAFE return String(StringView(text, STRING_LENGTH));
    }

    // Field by field, data4 byte by byte.
    friend constexpr auto operator<=>(const Guid &lhs, const Guid &rhs) -> std::strong_ordering
    {
      if (const auto order = lhs.data1 <=> rhs.data1; order != 0)
      {
        return order;
      }
      if (const auto order = lhs.data2 <=> rhs.data2; order != 0)
      {
        return order;
      }
      if (const auto order = lhs.data3 <=> rhs.data3; order != 0)
      {
        return order;
      }
      const std::span<const u8, 8> others(rhs.data4);
      usize pos = 0;
      for (const u8 byte : lhs.data4)
      {
        if (const auto order = byte <=> others[pos++]; order != 0)
        {
          return order;
        }
      }
      return std::strong_ordering::equal;
    }

    friend constexpr auto operator==(const Guid &lhs, const Guid &rhs) -> bool
    {
      return (lhs <=> rhs) == 0;
    }

private:
    [[nodiscard]] static constexpr auto hex_value(char c) -> i32
    {
      if (c >= '0' && c <= '9')
      {
        return c - '0';
      }
      if (c >= 'a' && c <= 'f')
      {
        return c - 'a' + 10;
      }
      if (c >= 'A' && c <= 'F')
      {
        return c - 'A' + 10;
      }
      return -1;
    }
  };

  static_assert(sizeof(Guid) == 16 && alignof(Guid) == 4, "Guid must match EFI_GUID's layout");
  static_assert(std::is_standard_layout_v<Guid> && std::is_trivially_copyable_v<Guid>);
  static_assert(std::has_unique_object_representations_v<Guid>, "Guid hashes by its bytes");
} // namespace au

namespace au::detail
{
  // Not constexpr on purpose: a "..."_guid literal that doesn't parse calls it, which stops the
  // build at that literal.
  inline auto invalid_guid_literal() noexcept -> void
  {
  }
} // namespace au::detail

export namespace au::literals
{
  // "5b1b31a1-9562-11d2-8e3f-00a0c969723b"_guid, checked when it compiles.
  consteval auto operator""_guid(const char *text, usize len) -> Guid
  {
    // SAFETY: the compiler passes the literal and its length.
    AU_UNSAFE const Option<Guid> guid = Guid::parse(StringView(text, len));
    if (guid.is_none())
    {
      detail::invalid_guid_literal();
      return {};
    }
    return *guid;
  }
} // namespace au::literals

export namespace au
{
  template<typename... Args>
  [[nodiscard]] inline auto fail(StringView fmt, AU_NULL_TERMINATED const Args &...args) -> Unexpected<String>
  {
    return fail(String::format(fmt, args...));
  }

  // With a number for the caller, which every error of a library should have:
  //
  //   return fail(Status::NotFound, "there is no USB device {:04x}:{:04x}", vendor, product);
  //
  // Without arguments the text is taken as it is, braces included.
  template<typename... Args>
  [[nodiscard]] inline auto fail(Status status, StringView fmt, AU_NULL_TERMINATED const Args &...args)
      -> Unexpected<Error>
  {
    if constexpr (sizeof...(Args) == 0)
      return fail(Error::with_status(status, String(fmt)));
    else
      return fail(Error::with_status(status, String::format(fmt, args...)));
  }
} // namespace au

// Auxid's strings format like string_view, width, fill and precision included, au::Guid as its
// lowercase text form (likewise), and au::Error
// formats the way Error::describe() renders it, so a Result's error can go straight into a "{}"
// (logs, fail(), String::format).
#if !AUXID_FREESTANDING || AUXID_HAS_FP_REGISTERS
template<>
struct AU_TRUSTED("only for fmt, which uses it while the text exists") fmt::formatter<au::StringView>
    : fmt::formatter<fmt::string_view>
{
  // SAFETY: fmt only uses the text during this call.
  AU_UNSAFE auto format(const au::StringView &sv, fmt::format_context &ctx) const -> fmt::format_context::iterator
  {
    return fmt::formatter<fmt::string_view>::format(fmt::string_view{sv.data(), sv.size()}, ctx);
  }
};

template<>
struct AU_TRUSTED("only for fmt, which uses it while the text exists")
    fmt::formatter<au::containers::BasicString<au::memory::HeapAllocator>> : fmt::formatter<fmt::string_view>
{
  // SAFETY: fmt only uses the text during this call.
  AU_UNSAFE auto format(const au::containers::BasicString<au::memory::HeapAllocator> &s, fmt::format_context &ctx) const
      -> fmt::format_context::iterator
  {
    return fmt::formatter<fmt::string_view>::format(fmt::string_view{s.data(), s.size()}, ctx);
  }
};

template<>
struct AU_TRUSTED("only for fmt, which uses it while the text exists") fmt::formatter<au::Guid>
    : fmt::formatter<fmt::string_view>
{
  // SAFETY: fmt only uses the text during this call.
  AU_UNSAFE auto format(const au::Guid &guid, fmt::format_context &ctx) const -> fmt::format_context::iterator
  {
    char text[au::Guid::STRING_LENGTH] = {};
    guid.write_string(text);
    return fmt::formatter<fmt::string_view>::format(fmt::string_view{text, au::Guid::STRING_LENGTH}, ctx);
  }
};

template<>
struct AU_TRUSTED("only for fmt, which uses it while the text exists") fmt::formatter<au::Error>
    : fmt::formatter<fmt::string_view>
{
  // SAFETY: fmt only uses the text during this call.
  AU_UNSAFE auto format(const au::Error &error, fmt::format_context &ctx) const -> fmt::format_context::iterator
  {
    const auto text = error.describe();
    return fmt::formatter<fmt::string_view>::format(fmt::string_view{text.data(), text.size()}, ctx);
  }
};
#endif
