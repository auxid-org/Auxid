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

// The library's one copy of the vendored {fmt}'s non-template functions, which
// <auxid/format.hpp> declares. Compiled into both libauxid and libauxid-core. This is fmt's own src/format.cc, without
// the locale instantiations (FMT_USE_LOCALE is 0).

#include <auxid/macros.hpp>

// Like auxid.containers, libauxid-core has no fmt without floating-point registers.
#if !AUXID_FREESTANDING || AUXID_HAS_FP_REGISTERS
#  define AUXID_FMT_IMPLEMENTATION
#  include <auxid/format.hpp>

FMT_BEGIN_NAMESPACE

namespace detail
{
  template FMT_API auto dragonbox::to_decimal(float x) noexcept -> dragonbox::decimal_fp<float>;
  template FMT_API auto dragonbox::to_decimal(double x) noexcept -> dragonbox::decimal_fp<double>;

  template FMT_API auto thousands_sep_impl(locale_ref) -> thousands_sep_result<char>;
  template FMT_API auto decimal_point_impl(locale_ref) -> char;

  template FMT_API auto thousands_sep_impl(locale_ref) -> thousands_sep_result<wchar_t>;
  template FMT_API auto decimal_point_impl(locale_ref) -> wchar_t;
} // namespace detail

FMT_END_NAMESPACE

#endif
