// Auxid: The Rigid C++ Platform.
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// SPDX-License-Identifier: Apache-2.0 OR MIT
// This source code is licensed under the Apache License, Version 2.0, or the MIT License, at your option.
// Copies of both licenses are in the LICENSE-APACHE and LICENSE-MIT files at the root of this project.

#pragma once

#include <auxid/api.hpp>

// std::move in the AU_TRY macros.
#include <utility>

// Microsoft's own compiler (cl) is not supported: it has neither the statement expressions that
// AU_TRY needs nor checked arithmetic. Clang targets the same ABI, libraries and linker.
#if !defined(__clang__) && !defined(__GNUC__)
#  error "Auxid requires Clang, Clang-CL or GCC. On Windows, use clang-cl or clang++ instead of cl."
#endif

#if __cplusplus < 202002L
#  error "Auxid requires C++20 or newer."
#endif

#if defined(__x86_64__) || defined(_M_X64) || defined(_M_AMD64)
#  define AU_ARCH_X64 1
#elif defined(__aarch64__) || defined(_M_ARM64)
#  define AU_ARCH_ARM64 1
#elif defined(__wasm__) || defined(__wasm32__) || defined(__wasm64__)
#  define AU_ARCH_WASM 1
#else
#  warning "Auxid: Unknown Architecture."
#endif

// AUXID_FREESTANDING is 1 when building or using libauxid-core: no operating system,
// no C++ runtime beyond the freestanding headers, and the environment supplies the hooks
// in <auxid/freestanding.hpp>. docs/FREESTANDING.md is the contract.
#if !defined(AUXID_FREESTANDING)
#  define AUXID_FREESTANDING 0
#endif

// AUXID_HAS_FP_REGISTERS is 0 when the compiler may not use floating-point registers, as in
// kernels built with -mno-sse (x86-64) or -mgeneral-regs-only (AArch64). Such code can't touch
// float or double, and String::format, whose argument handling passes doubles, isn't available.
#if !defined(AUXID_HAS_FP_REGISTERS)
#  if (defined(__x86_64__) && !defined(__SSE2__) && !defined(_MSC_VER)) || (defined(__aarch64__) && !defined(__ARM_FP))
#    define AUXID_HAS_FP_REGISTERS 0
#  else
#    define AUXID_HAS_FP_REGISTERS 1
#  endif
#endif

#if defined(WIN32) || defined(_WIN32) || defined(__WIN32__) || defined(__NT__)
#  define AU_PLATFORM_WINDOWS 1
#elif __APPLE__
#  include <TargetConditionals.h>
#  define AU_PLATFORM_APPLE 1
#  define AU_PLATFORM_UNIX 1
#elif __linux__
#  define AU_PLATFORM_LINUX 1
#  define AU_PLATFORM_UNIX 1
#elif __wasm__
#  define AU_PLATFORM_WASM 1
#elif AUXID_FREESTANDING
// A kernel or bare-metal target: no platform, and none is needed.
#else
#  warning "Auxid: Unknown Platform."
#endif

#if !defined(AU_PLATFORM_WINDOWS)
#  define AU_PLATFORM_WINDOWS 0
#endif

#define AUXID_ATTR_CONST __attribute__((const))
#define AUXID_ATTR_PURE __attribute__((pure))

#undef stateless_fn
#undef readonly_fn

// stateless_fn: the function reads and writes nothing outside its arguments
//   (GCC __attribute__((const)) — no memory reads, not even through pointers).
// readonly_fn: the function may read program state but never writes it
//   (GCC __attribute__((pure))).
// Deliberately NOT named after the GCC attributes: their const/pure naming is
// famously inverted, and a mis-annotation is silent miscompilation, so these
// names must not reward or punish prior GCC knowledge.
#define stateless_fn AUXID_ATTR_CONST [[nodiscard]]
#define readonly_fn AUXID_ATTR_PURE [[nodiscard]]

#define AU_LIKELY(v) (__builtin_expect(!!(v), 1)) [[likely]]
#define AU_UNLIKELY(v) (__builtin_expect(!!(v), 0)) [[unlikely]]

#define AU_UNUSED(v) (void) (v)

// AU_UNSAFE marks a block, statement or declaration that does something Rigid C++ rejects: raw pointer
// arithmetic, pointer casts, C calls, manual memory. A `// SAFETY:` comment right above says why it is sound.
// auxid-validator, which defines __auxid_validator__, treats the marked code as Trusted and takes that comment as
// the reason, so a mark without one is an error. Means nothing to compilers. clang::suppress, because
// clang::annotate on a local variable costs optimizations.
//
// AU_IMPLICIT marks a constructor or conversion that is implicit on purpose.
//
// AU_IN(a) names what a reference, pointer or view borrows from: `const T &AU_IN(v) v` with the result
// `const T &AU_IN(v)` says that the result borrows from v. AU_IN(static) is valid for the whole program.
// AU_LIFETIME(a) on a class says that it holds borrows with lifetime a.
//
// AU_SEND("reason") on a class says that a value may go to another thread, and AU_SYNC("reason") that several
// threads may use one const value at the same time. Only classes with trusted code inside need them. For a class
// template, the type arguments must be both, or only what comes after the reason: send, sync or any.
// AU_NEEDS_SEND and AU_NEEDS_SYNC mark the parameter of a function that hands it to other threads.
// AU_NEEDS_TRUSTED("i is below size()") marks a function that relies on a promise nothing checks, so Strict code may
// only call it from AU_UNSAFE code. AU_NULL_TERMINATED marks a parameter that must be a string literal, or something
// else known to end in a null character, and a function that returns such text.
#if defined(__auxid_validator__)
#  define AU_UNSAFE [[clang::suppress("au::unsafe")]]
#  define AU_IMPLICIT [[clang::suppress("au::implicit")]]
#  define AU_IN(a) [[clang::annotate_type("au::in", #a)]]
#  define AU_LIFETIME(a) [[clang::annotate("au::lifetime:" #a)]]
#  define AU_SEND(reason, ...) [[clang::annotate("au::send", reason, #__VA_ARGS__)]]
#  define AU_SYNC(reason, ...) [[clang::annotate("au::sync", reason, #__VA_ARGS__)]]
#  define AU_NEEDS_SEND [[clang::annotate("au::needs_send")]]
#  define AU_NEEDS_SYNC [[clang::annotate("au::needs_sync")]]
#  define AU_NEEDS_TRUSTED(promise) [[clang::annotate("au::needs_trusted", promise)]]
#  define AU_NULL_TERMINATED [[clang::annotate("au::null_terminated")]]
#else
#  define AU_UNSAFE
#  define AU_IMPLICIT
#  define AU_IN(a)
#  define AU_LIFETIME(a)
#  define AU_SEND(...)
#  define AU_SYNC(...)
#  define AU_NEEDS_SEND
#  define AU_NEEDS_SYNC
#  define AU_NEEDS_TRUSTED(promise)
#  define AU_NULL_TERMINATED
#endif

#if defined(_MSC_VER)
#  define AUXID_NO_UNIQUE_ADDRESS [[msvc::no_unique_address]]
#else
#  define AUXID_NO_UNIQUE_ADDRESS [[no_unique_address]]
#endif

#define AU_CONCAT_IMPL(x, y) x##y
#define AU_CONCAT(x, y) AU_CONCAT_IMPL(x, y)
#define AU_UNIQUE_NAME(prefix) AU_CONCAT(prefix, __COUNTER__)

#define AU_ENSURE_CLASS_HAS_CONCEPT(cls, cpt)                                                                          \
  static_assert(cpt<cls>, "Class '" #cls "' must satisfy concept '" #cpt "'.")

// AU_TRY(expr) is the value of a Result, or returns its error from the function around it:
//
//   const u64 size = AU_TRY(filesystem::file_size(path));
//
// It can stand inside a larger expression, but which other parts of that expression have run when
// it returns is not defined. Give a value that owns something a variable of its own first.
// A Result<void> has no value: use AU_TRY_DISCARD.
#define AU_TRY_IMPL(expr, res_name)                                                                                    \
  __extension__({                                                                                                      \
    auto res_name = (expr);                                                                                            \
    if (res_name.is_err())                                                                                             \
    {                                                                                                                  \
      return au::fail(std::move(res_name.unwrap_err()));                                                               \
    }                                                                                                                  \
    std::move(res_name.unwrap());                                                                                      \
  })

#define AU_TRY(expr) AU_TRY_IMPL(expr, AU_UNIQUE_NAME(_au_try_res_))

// The older spelling of `auto name = AU_TRY(expr)`.
#define AU_TRY_VAR(name, expr) auto name = AU_TRY(expr)

#define AU_TRY_DISCARD_IMPL(expr, res_name)                                                                            \
  {                                                                                                                    \
    auto res_name = (expr);                                                                                            \
    if (res_name.is_err())                                                                                             \
    {                                                                                                                  \
      return au::fail(std::move(res_name.unwrap_err()));                                                               \
    }                                                                                                                  \
  }

#define AU_TRY_DISCARD(expr) AU_TRY_DISCARD_IMPL(expr, AU_UNIQUE_NAME(_au_try_discard_res_))
