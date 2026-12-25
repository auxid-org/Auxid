// Auxid: The Rigid C++ Platform.
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// SPDX-License-Identifier: Apache-2.0 OR MIT
// This source code is licensed under the Apache License, Version 2.0, or the MIT License, at your option.
// Copies of both licenses are in the LICENSE-APACHE and LICENSE-MIT files at the root of this project.

// The base for a C API over an Auxid library (docs/C-API.md). Not part of `import auxid;`.

module;

#include <auxid/macros.hpp>

#include <cstddef>
#include <cstring>
#include <type_traits>
#include <utility>

export module auxid.capi;

import auxid.core;
import auxid.memory;
import auxid.containers;

export namespace au::capi
{
  // ---- Versions

  // The layout of the PREFIX_MAKE_VERSION macro of a C header: 10 bits, 10 bits, 12 bits.
  [[nodiscard]] constexpr auto make_version(u32 major, u32 minor, u32 patch) -> u32
  {
    return (major << 22) | (minor << 12) | patch;
  }

  // Whether a program built with the header of one version can use the library of another. Before 1.0 every minor
  // release may break the API. From 1.0 on, the library must have the same major version and not be older.
  [[nodiscard]] constexpr auto is_compatible(u32 header, u32 library) -> bool
  {
    const u32 header_minor = (header >> 12) & 0x3FF;
    const u32 library_minor = (library >> 12) & 0x3FF;
    if ((header >> 22) != (library >> 22))
      return false;
    return (library >> 22) == 0 ? header_minor == library_minor : header_minor <= library_minor;
  }

  // ---- Values

  template<typename C, typename Cpp>
  constexpr bool SAME_LAYOUT = sizeof(C) == sizeof(Cpp) && alignof(C) == alignof(Cpp) &&
                               std::is_trivially_copyable_v<C> && std::is_trivially_copyable_v<Cpp>;

  // Copies a plain value into its C twin, such as a vector of three floats.
  template<typename C, typename Cpp> [[nodiscard]] auto to_c(const Cpp &value) -> C
  {
    static_assert(SAME_LAYOUT<C, Cpp>, "the C type needs the same size and alignment, and both must be plain data");
    C result;
    // SAFETY: both are plain data of the same size, which was checked above.
    AU_UNSAFE std::memcpy(&result, &value, sizeof(C));
    return result;
  }

  // A size for a 32-bit field of a C struct. Stops the program instead of cutting it off.
  [[nodiscard]] inline auto to_count(usize size) -> u32
  {
    if (size > 0xFFFFFFFF)
      panic("a size does not fit in the 32 bits of the C API");
    return static_cast<u32>(size);
  }

  // Fills a C struct of a pointer and a size, in this order, that shows text. The text must outlive it.
  template<typename Text> [[nodiscard]] auto to_c_text(StringView text) -> Text
  {
    return Text{text.data(), to_count(text.size())};
  }

  // Fills a C struct of a pointer and a size, in this order, that shows a list. The list must outlive it. The elements
  // of the C struct can be the C twin of Cpp.
  template<typename List, typename Cpp> [[nodiscard]] auto to_c_list(Span<const Cpp> list) -> List
  {
    using C = std::remove_cv_t<std::remove_pointer_t<decltype(List::data)>>;
    static_assert(SAME_LAYOUT<C, Cpp>, "the C type needs the same size and alignment, and both must be plain data");
    // SAFETY: both element types are plain data with the same size and alignment, which was checked above.
    AU_UNSAFE return List{reinterpret_cast<const C *>(list.data()), to_count(list.size())};
  }

  // ---- Structs that can grow
  //
  // The first member of such a struct is `uint32_t struct_size`, and the caller sets it to the size that its header
  // knew. New members are only added at the end, and zero means the default.

  template<typename T> constexpr auto check_sized_struct() -> void
  {
    static_assert(std::is_trivially_copyable_v<T> && std::is_standard_layout_v<T>, "a struct of a C header");
    static_assert(std::is_same_v<decltype(T::struct_size), u32> && offsetof(T, struct_size) == 0,
                  "the first member must be uint32_t struct_size");
  }

  // Copies what the caller's struct has, and leaves the rest zero. Null gives a struct of zeros. False if struct_size
  // was not set.
  template<typename T>
  AU_NEEDS_TRUSTED("in is null or has as many readable bytes as its struct_size says")
  [[nodiscard]] auto read_struct(const T *in, T &out) -> bool
  {
    check_sized_struct<T>();
    out = T{};
    if (in == nullptr)
      return true;

    u32 size = 0;
    // SAFETY: in is not null, and the caller promises a struct that starts with its size.
    AU_UNSAFE std::memcpy(&size, in, sizeof(size));
    if (size < sizeof(u32))
      return false;
    if (size > sizeof(T))
      size = sizeof(T);
    // SAFETY: the caller promises struct_size readable bytes, and size is not more than that or than out has.
    AU_UNSAFE std::memcpy(&out, in, size);
    out.struct_size = size;
    return true;
  }

  // Copies value to the caller, as far as the caller's struct_size reaches, which stays as it is. False if out is null
  // or struct_size was not set.
  template<typename T>
  AU_NEEDS_TRUSTED("out is null or has as many writable bytes as its struct_size says")
  [[nodiscard]] auto write_struct(const T &value, T *out) -> bool
  {
    check_sized_struct<T>();
    if (out == nullptr)
      return false;

    u32 size = 0;
    // SAFETY: out is not null, and the caller promises a struct that starts with its size.
    AU_UNSAFE std::memcpy(&size, out, sizeof(size));
    if (size < sizeof(u32))
      return false;
    T copy = value;
    copy.struct_size = size;
    // SAFETY: the caller promises struct_size writable bytes, and no more than that and than copy has is written.
    AU_UNSAFE std::memcpy(out, &copy, size < sizeof(T) ? size : sizeof(T));
    return true;
  }

  // ---- Handles
  //
  // struct MyHandle { Value value; } in the library is only a name in the C header.

  // Moves value into a new handle, which the C caller owns until it is given back to destroy_handle.
  template<typename Handle, typename Value> [[nodiscard]] auto make_handle(Value &&value) -> Handle *
  {
    return memory::make_box<Handle>(Handle{std::forward<Value>(value)}).release();
  }

  // Null is allowed.
  template<typename Handle>
  AU_NEEDS_TRUSTED("handle is null, or came from make_handle and is not used again")
  auto destroy_handle(Handle *handle) -> void
  {
    if (handle == nullptr)
      return;
    // SAFETY: the caller gives back a handle of make_handle, once.
    AU_UNSAFE memory::Box<Handle> owner(handle);
  }
} // namespace au::capi
