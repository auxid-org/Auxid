// auxid-validator: the macros that C++ code uses to talk to the validator.
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// SPDX-License-Identifier: Apache-2.0 OR MIT
// This source code is licensed under the Apache License, Version 2.0, or the MIT License, at your option.
// Copies of both licenses are in the LICENSE-APACHE and LICENSE-MIT files at the root of this project.

// An ordinary compiler sees nothing here: every macro expands to nothing, or to a statement that
// does nothing. The validator defines __auxid_validator__ and reads the attributes and calls below.
//
// clang-format off
//   AU_PROFILE(strict);                    The rule profile of this file: strict, standard, legacy or trusted.
//   AU_PROFILE(trusted, "reason");         Trusted files say why.
//   class AU_LIFETIME(a) T                 T holds borrows with lifetime a.
//   StringView AU_IN(a) x                  x borrows with lifetime a. AU_IN(self): from the object. AU_IN(static): forever.
//   AU_TRUSTED("reason") { ... }           A block, or a function, that the borrow checker does not check.
//   class AU_SEND("reason") T              T may go to another thread, though trusted code or a pointer in it hides that.
//   class AU_SYNC("reason") T              Several threads may use one const T at the same time.
//   class AU_SYNC("reason", send) T        Its type arguments only need to be send. Or sync, or any. The default is both.
//   class AU_SORTABLE("reason") T          Its == and < agree and never contradict themselves, and a copy or move has the
//                                          same value. So std::sort may be used with it.
//   AU_NEEDS_SEND F f                      A parameter that goes to another thread. On a function: its object does.
//   AU_NEEDS_SYNC const T &x               A parameter that several threads use at the same time.
//   AU_CALLED_LATER F f                    A function that is called later, by code that only sees the types it works with.
//   AU_NEEDS_TRUSTED("i < size()") f(i)    Only trusted code may call f, because nothing checks what it needs.
//   AU_NULL_TERMINATED const char *s       A parameter that must be a literal, or something else known to end in '\0'.
//                                          On a function: its result is.
//   AU_REQUIRES(condition);                What the function needs. Checked on entry under RIGID_RUNTIME_VALIDATION.
//   AU_ENSURES(result, condition);         What the function promises about its result. Checked by check --sanitize.
//   AU_INVARIANT(condition);               In a class: what is true of each object between calls. Checked by check --sanitize.
//   AU_ASSERT(condition);                  What is true here. Checked under RIGID_RUNTIME_VALIDATION too.
//   AU_EXAMPLE(f(2) == 4);                 A call of the function that it is in, and what is true of it. The validator
//                                          evaluates it. It cannot use the parameters, and never runs in the program.
//   AU_PROVEN;                             The promise must be proven in Lean.
// clang-format on

#pragma once

#define AU_VALIDATOR_CONCAT_IMPL(x, y) x##y
#define AU_VALIDATOR_CONCAT(x, y) AU_VALIDATOR_CONCAT_IMPL(x, y)

#if defined(__auxid_validator__)

namespace au::validator
{
  template<typename F> constexpr auto requires_(const F &) -> void
  {
  }

  template<typename F> constexpr auto assert_(const F &) -> void
  {
  }

  template<typename F> constexpr auto ensures_(const F &) -> void
  {
  }

  template<typename F> constexpr auto example_(const F &) -> void
  {
  }

  constexpr auto proven_() -> void
  {
  }
} // namespace au::validator

#  define AU_PROFILE(profile, ...)                                                                                     \
    struct[[clang::annotate("au::profile:" #profile __VA_OPT__(, ) __VA_ARGS__)]] AU_VALIDATOR_CONCAT(                 \
        au_validator_profile_, __LINE__)
#  define AU_LIFETIME(a) [[clang::annotate("au::lifetime:" #a)]]
#  define AU_IN(a) [[clang::annotate_type("au::in", #a)]]
#  define AU_TRUSTED(reason) [[clang::suppress("au::trusted", reason)]]
#  define AU_SEND(reason, ...) [[clang::annotate("au::send", reason, #__VA_ARGS__)]]
#  define AU_SYNC(reason, ...) [[clang::annotate("au::sync", reason, #__VA_ARGS__)]]
#  define AU_SORTABLE(reason) [[clang::annotate("au::sortable", reason)]]
#  define AU_NEEDS_SEND [[clang::annotate("au::needs_send")]]
#  define AU_NEEDS_SYNC [[clang::annotate("au::needs_sync")]]
#  define AU_CALLED_LATER [[clang::annotate("au::called_later")]]
#  define AU_NEEDS_TRUSTED(promise) [[clang::annotate("au::needs_trusted", promise)]]
#  define AU_NULL_TERMINATED [[clang::annotate("au::null_terminated")]]
#  define AU_REQUIRES(...) ::au::validator::requires_([&]() -> bool { return static_cast<bool>(__VA_ARGS__); })
#  define AU_ASSERT(...) ::au::validator::assert_([&]() -> bool { return static_cast<bool>(__VA_ARGS__); })
#  define AU_ENSURES(result, ...)                                                                                      \
    ::au::validator::ensures_([&](const auto &result) -> bool { return static_cast<bool>(__VA_ARGS__); })
#  define AU_EXAMPLE(...) ::au::validator::example_([]() -> bool { return static_cast<bool>(__VA_ARGS__); })
// It is `inline` because the compiled form of a module may leave out other functions.
#  define AU_INVARIANT(...)                                                                                            \
    [[clang::annotate("au::invariant")]] inline auto AU_VALIDATOR_CONCAT(au_invariant_, __LINE__)() const -> bool      \
    {                                                                                                                  \
      return static_cast<bool>(__VA_ARGS__);                                                                           \
    }                                                                                                                  \
    static_assert(true, "")
#  define AU_PROVEN ::au::validator::proven_()
// Only for containers: whether --inputs is trying the function out, and then, if a member of a union is alive.
#  define AU_TRIED_OUT __builtin_is_constant_evaluated()
#  define AU_TRIED_OUT_ALIVE(...)                                                                                      \
    __extension__({                                                                                                    \
      bool au_alive = false;                                                                                           \
      _Pragma("clang diagnostic push") _Pragma("clang diagnostic ignored \"-Wc++23-extensions\"") if consteval         \
      {                                                                                                                \
        au_alive = __builtin_is_within_lifetime(&(__VA_ARGS__));                                                       \
      }                                                                                                                \
      _Pragma("clang diagnostic pop") au_alive;                                                                        \
    })

#else

#  define AU_PROFILE(...) static_assert(true, "")
#  define AU_LIFETIME(a)
#  define AU_IN(a)
#  define AU_TRUSTED(reason)
#  define AU_SEND(...)
#  define AU_SYNC(...)
#  define AU_SORTABLE(...)
#  define AU_NEEDS_SEND
#  define AU_NEEDS_SYNC
#  define AU_CALLED_LATER
#  define AU_NEEDS_TRUSTED(promise)
#  define AU_NULL_TERMINATED
#  define AU_ENSURES(...) static_cast<void>(0)
#  define AU_EXAMPLE(...) static_cast<void>(0)
#  define AU_PROVEN static_cast<void>(0)
#  define AU_TRIED_OUT false
#  define AU_TRIED_OUT_ALIVE(...) false

#  if defined(RIGID_RUNTIME_VALIDATION)
// What a false AU_REQUIRES or AU_ASSERT does. Define it before including this header to call your own panic.
// `auxid-validator check --sanitize` understands "file:line: panic: message", and a stack trace after it.
#    if !defined(AU_VALIDATOR_PANIC)
#      include <cstdio>
#      include <cstdlib>
#      if defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)
#        define AU_VALIDATOR_TRACE 1
#      elif defined(__has_feature)
#        if __has_feature(address_sanitizer) || __has_feature(thread_sanitizer)
#          define AU_VALIDATOR_TRACE 1
#        endif
#      endif
#      if defined(AU_VALIDATOR_TRACE)
#        include <sanitizer/common_interface_defs.h>
#      endif
namespace au::validator
{
  [[noreturn]] inline auto panic_(const char *file, int line, const char *message) -> void
  {
    std::fprintf(stderr, "%s:%d: panic: %s\n", file, line, message);
    std::fflush(stderr);
#      if defined(AU_VALIDATOR_TRACE)
    char text[1024]; // Again, because the trace may go to a file.
    std::snprintf(text, sizeof(text), "%s:%d: panic: %s", file, line, message);
    __sanitizer_report_error_summary(text);
    __sanitizer_print_stack_trace();
#      endif
#      if defined(_WIN32)
    _set_abort_behavior(0, _WRITE_ABORT_MSG); // Otherwise a debug build opens a window and waits.
#      endif
    std::abort();
  }
} // namespace au::validator

#      define AU_VALIDATOR_PANIC(message) ::au::validator::panic_(__FILE__, __LINE__, message)
#    endif
#    define AU_VALIDATOR_CHECK(name, ...)                                                                              \
      (static_cast<bool>(__VA_ARGS__) ? static_cast<void>(0)                                                           \
                                      : static_cast<void>(AU_VALIDATOR_PANIC(name " failed: " #__VA_ARGS__)))
#    define AU_REQUIRES(...) AU_VALIDATOR_CHECK("AU_REQUIRES", __VA_ARGS__)
#    define AU_ASSERT(...) AU_VALIDATOR_CHECK("AU_ASSERT", __VA_ARGS__)
// Nothing calls this by itself. `auxid-validator check --sanitize` compiles copies of the files in which every public
// function that can change the object starts with an invariant_, which calls it at the end.
#    define AU_INVARIANT(...)                                                                                          \
      auto AU_VALIDATOR_CONCAT(au_invariant_, __LINE__)() const -> void                                                \
      {                                                                                                                \
        AU_VALIDATOR_CHECK("AU_INVARIANT", __VA_ARGS__);                                                               \
      }                                                                                                                \
      static_assert(true, "")
// AU_ENSURES cannot see the result by itself. `auxid-validator check --sanitize` compiles copies of the files in which
// it is AU_VALIDATOR_PROMISE, and the body of the function is given to ensured_.
#    define AU_VALIDATOR_UNWRAP(...) __VA_ARGS__
#    define AU_VALIDATOR_PROMISE(name, copies, result, ...)                                                            \
      const auto name = [&AU_VALIDATOR_UNWRAP copies](const auto &result) -> void {                                    \
        AU_VALIDATOR_CHECK("AU_ENSURES", __VA_ARGS__);                                                                 \
      }

namespace au::validator
{
  template<typename F, typename... P> constexpr auto ensured_(F &&body, const P &...promises) -> decltype(auto)
  {
    decltype(auto) result = body();
    (promises(result), ...);
    return result;
  }

  struct Entered_
  {
    const void *self;
    const Entered_ *before;
  };

  // The objects of class T that this thread is in a function of.
  template<typename T> inline thread_local const Entered_ *g_entered = nullptr;

  // Only the first function that enters an object checks it. Those that it calls may find it half changed.
  template<typename T, typename F> class invariant_
  {
public:
    constexpr invariant_(const T *self, F check) : m_check(check)
    {
      if (__builtin_is_constant_evaluated())
        return;
      for (const Entered_ *e = g_entered<T>; e; e = e->before)
        m_first = m_first && e->self != self;
      m_entered = {self, g_entered<T>};
      g_entered<T> = &m_entered;
    }

    invariant_(const invariant_ &) = delete;
    auto operator=(const invariant_ &) -> invariant_ & = delete;

    constexpr ~invariant_()
    {
      if (__builtin_is_constant_evaluated())
        return;
      g_entered<T> = m_entered.before;
      if (m_first)
        m_check();
    }

private:
    F m_check;
    Entered_ m_entered{nullptr, nullptr};
    bool m_first = true;
  };
} // namespace au::validator
#  else
#    define AU_INVARIANT(...) static_assert(true, "")
#    define AU_REQUIRES(...) static_cast<void>(0)
#    define AU_ASSERT(...) static_cast<void>(sizeof(static_cast<bool>(__VA_ARGS__))) // Not run, but no longer unused.
#  endif

#endif
