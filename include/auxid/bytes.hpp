// Auxid: The Rigid C++ Platform.
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// SPDX-License-Identifier: Apache-2.0 OR MIT
// This source code is licensed under the Apache License, Version 2.0, or the MIT License, at your option.
// Copies of both licenses are in the LICENSE-APACHE and LICENSE-MIT files at the root of this project.

// Numbers in bytes from outside: file formats, network packets, tables from firmware. The byte order is always in the
// name, and nothing here needs a cast. A plain header, for code with and without `import auxid;`, also in a kernel.
//
//   bytes::load_le<u32, 16>(header)       A fixed place in a buffer of a fixed size. The compiler checks that it fits.
//   bytes::try_load_le<u32>(data, at)     Any other place. Empty if it is outside, so it is right for an `at` from the
//   data. bytes::Reader                         One value after the other. bytes::Writer                         The
//   same for output.

#pragma once

#include <auxid/validator.hpp>

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <type_traits>

namespace au::bytes
{
  template<typename T>
  concept Number = std::integral<T> && !std::same_as<std::remove_cv_t<T>, bool> && sizeof(T) <= 8;

  namespace detail
  {
    // These four expect that there are enough bytes.
    template<Number T> [[nodiscard]] constexpr auto join_le(std::span<const std::uint8_t> from) -> T
    {
      std::uint64_t value = 0;
      unsigned shift = 0;
      for (const std::uint8_t byte : from.first(sizeof(T)))
      {
        value |= static_cast<std::uint64_t>(byte) << (shift & 63U);
        shift += 8;
      }
      return static_cast<T>(value);
    }

    template<Number T> [[nodiscard]] constexpr auto join_be(std::span<const std::uint8_t> from) -> T
    {
      std::uint64_t value = 0;
      for (const std::uint8_t byte : from.first(sizeof(T)))
        value = (value << 8U) | byte;
      return static_cast<T>(value);
    }

    template<Number T> constexpr auto split_le(std::span<std::uint8_t> to, T number) -> void
    {
      auto value = static_cast<std::uint64_t>(number);
      for (std::uint8_t &byte : to.first(sizeof(T)))
      {
        byte = static_cast<std::uint8_t>(value & 0xFFU);
        value >>= 8U;
      }
    }

    template<Number T> constexpr auto split_be(std::span<std::uint8_t> to, T number) -> void
    {
      const auto value = static_cast<std::uint64_t>(number);
      unsigned shift = 8 * sizeof(T);
      for (std::uint8_t &byte : to.first(sizeof(T)))
      {
        shift -= 8;
        byte = static_cast<std::uint8_t>((value >> (shift & 63U)) & 0xFFU);
      }
    }
  } // namespace detail

  // Whether `count` bytes from `at` on are inside `size`. Never overflows.
  [[nodiscard]] constexpr auto fits(std::size_t size, std::size_t at, std::size_t count) -> bool
  {
    AU_EXAMPLE(fits(8, 4, 4));
    AU_EXAMPLE(!fits(8, 5, 4));
    AU_EXAMPLE(!fits(8, SIZE_MAX, 4));
    return at <= size && count <= size - at;
  }

  // ---- A fixed place in a buffer of a fixed size

  template<Number T, std::size_t At, std::size_t Size>
    requires(Size != std::dynamic_extent)
  [[nodiscard]] constexpr auto load_le(std::span<const std::uint8_t, Size> from) -> T
  {
    static_assert(fits(Size, At, sizeof(T)), "this is outside the buffer");
    return detail::join_le<T>(from.template subspan<At, sizeof(T)>());
  }

  template<Number T, std::size_t At, std::size_t Size>
    requires(Size != std::dynamic_extent)
  [[nodiscard]] constexpr auto load_be(std::span<const std::uint8_t, Size> from) -> T
  {
    static_assert(fits(Size, At, sizeof(T)), "this is outside the buffer");
    return detail::join_be<T>(from.template subspan<At, sizeof(T)>());
  }

  // ---- Any place

  // The first `Size` bytes from `at` on, for the functions above. Empty if they are not all there.
  template<std::size_t Size>
  [[nodiscard]] constexpr auto try_take(std::span<const std::uint8_t> from, std::size_t at)
      -> std::optional<std::span<const std::uint8_t, Size>>
  {
    if (!fits(from.size(), at, Size))
      return std::nullopt;
    return from.subspan(at).template first<Size>();
  }

  template<Number T>
  [[nodiscard]] constexpr auto try_load_le(std::span<const std::uint8_t> from, std::size_t at) -> std::optional<T>
  {
    if (!fits(from.size(), at, sizeof(T)))
      return std::nullopt;
    return detail::join_le<T>(from.subspan(at, sizeof(T)));
  }

  template<Number T>
  [[nodiscard]] constexpr auto try_load_be(std::span<const std::uint8_t> from, std::size_t at) -> std::optional<T>
  {
    if (!fits(from.size(), at, sizeof(T)))
      return std::nullopt;
    return detail::join_be<T>(from.subspan(at, sizeof(T)));
  }

  // Say whether there was room. Without it, nothing is written.
  template<Number T>
  [[nodiscard]] constexpr auto try_store_le(std::span<std::uint8_t> to, std::size_t at, std::type_identity_t<T> number)
      -> bool
  {
    if (!fits(to.size(), at, sizeof(T)))
      return false;
    detail::split_le<T>(to.subspan(at, sizeof(T)), number);
    return true;
  }

  template<Number T>
  [[nodiscard]] constexpr auto try_store_be(std::span<std::uint8_t> to, std::size_t at, std::type_identity_t<T> number)
      -> bool
  {
    if (!fits(to.size(), at, sizeof(T)))
      return false;
    detail::split_be<T>(to.subspan(at, sizeof(T)), number);
    return true;
  }

  // ---- One after the other

  // Reads values from front to back. A read that does not fit gives nothing and stays where it is.
  //
  //   bytes::Reader reader(packet);
  //   const auto length = reader.read_be<u16>();
  //   if (!length)
  //     return fail(Status::ParseError, "the packet ends before its length");
  //   const auto body = reader.take(*length);
  class AU_LIFETIME(data) Reader
  {
public:
    constexpr explicit Reader(std::span<const std::uint8_t> AU_IN(data) from) : m_rest(from)
    {
    }

    template<Number T> [[nodiscard]] constexpr auto read_le() -> std::optional<T>
    {
      const auto value = try_load_le<T>(m_rest, 0);
      if (value)
        m_rest = m_rest.subspan(sizeof(T));
      return value;
    }

    template<Number T> [[nodiscard]] constexpr auto read_be() -> std::optional<T>
    {
      const auto value = try_load_be<T>(m_rest, 0);
      if (value)
        m_rest = m_rest.subspan(sizeof(T));
      return value;
    }

    // The next `count` bytes.
    [[nodiscard]] constexpr auto take(std::size_t count) -> std::optional<std::span<const std::uint8_t>> AU_IN(data)
    {
      if (count > m_rest.size())
        return std::nullopt;
      const std::span<const std::uint8_t> part = m_rest.first(count);
      m_rest = m_rest.subspan(count);
      return part;
    }

    [[nodiscard]] constexpr auto skip(std::size_t count) -> bool
    {
      if (count > m_rest.size())
        return false;
      m_rest = m_rest.subspan(count);
      return true;
    }

    // What was not read yet.
    [[nodiscard]] constexpr auto rest() const -> std::span<const std::uint8_t> AU_IN(data)
    {
      return m_rest;
    }

    [[nodiscard]] constexpr auto remaining() const -> std::size_t
    {
      return m_rest.size();
    }

    [[nodiscard]] constexpr auto is_at_end() const -> bool
    {
      return m_rest.empty();
    }

private:
    std::span<const std::uint8_t> AU_IN(data) m_rest;
  };

  // Writes values from front to back, and says each time whether there was room. Without it, nothing is written.
  class AU_LIFETIME(data) Writer
  {
public:
    constexpr explicit Writer(std::span<std::uint8_t> AU_IN(data) to) : m_to(to)
    {
    }

    template<Number T> [[nodiscard]] constexpr auto write_le(std::type_identity_t<T> number) -> bool
    {
      if (!try_store_le<T>(m_to, m_written, number))
        return false;
      m_written += sizeof(T);
      return true;
    }

    template<Number T> [[nodiscard]] constexpr auto write_be(std::type_identity_t<T> number) -> bool
    {
      if (!try_store_be<T>(m_to, m_written, number))
        return false;
      m_written += sizeof(T);
      return true;
    }

    [[nodiscard]] constexpr auto write_bytes(std::span<const std::uint8_t> from) -> bool
    {
      if (!fits(m_to.size(), m_written, from.size()))
        return false;
      std::size_t at = 0;
      for (std::uint8_t &byte : m_to.subspan(m_written, from.size()))
      {
        byte = from[at];
        ++at;
      }
      m_written += from.size();
      return true;
    }

    [[nodiscard]] constexpr auto write_zeros(std::size_t count) -> bool
    {
      if (!fits(m_to.size(), m_written, count))
        return false;
      for (std::uint8_t &byte : m_to.subspan(m_written, count))
        byte = 0;
      m_written += count;
      return true;
    }

    // How many bytes were written, from the start of the buffer on.
    [[nodiscard]] constexpr auto written() const -> std::size_t
    {
      return m_written;
    }

    [[nodiscard]] constexpr auto remaining() const -> std::size_t
    {
      return m_to.size() - m_written;
    }

private:
    std::span<std::uint8_t> AU_IN(data) m_to;
    std::size_t m_written = 0;
  };
} // namespace au::bytes
