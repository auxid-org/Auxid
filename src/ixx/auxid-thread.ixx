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

#include <auxid/format.hpp>
#include <mutex>
#include <tuple>
#include <type_traits>
#include <utility>

export module auxid.thread;

export import auxid.core;
import auxid.containers;

export namespace au
{
  template<typename MutexType> class AU_LIFETIME(mutex) LockGuard
  {
public:
    explicit LockGuard(MutexType &AU_IN(mutex) m) : m_mutex(m)
    {
      // SAFETY: the calling thread does not hold it yet, as for std::lock_guard.
      AU_UNSAFE m_mutex.lock();
    }

    ~LockGuard()
    {
      // SAFETY: locked by the constructor, and the mutex outlives its guard.
      AU_UNSAFE m_mutex.unlock();
    }

    LockGuard(const LockGuard &) = delete;
    auto operator=(const LockGuard &) -> LockGuard & = delete;

private:
    MutexType &AU_IN(mutex) m_mutex;
  };

  class AUXID_API Logger
  {
public:
    enum ELevel
    {
      LEVEL_TRACE,
      LEVEL_DEBUG,
      LEVEL_INFO,
      LEVEL_WARN,
      LEVEL_ERROR
    };

    typedef void (*LogHandler_FuncT)(const char *msg, ELevel level);

public:
    template<typename... Args>
    // SAFETY: fmt checked args against the format string when this compiled, and they outlive the call.
    AU_UNSAFE auto trace(fmt::format_string<Args...> fmt, AU_NULL_TERMINATED const Args &...args) -> void
    {
      log_impl(LEVEL_TRACE, format_view(fmt.get()), fmt::make_format_args(args...));
    }

    template<typename... Args>
    // SAFETY: fmt checked args against the format string when this compiled, and they outlive the call.
    AU_UNSAFE auto debug(fmt::format_string<Args...> fmt, AU_NULL_TERMINATED const Args &...args) -> void
    {
      log_impl(LEVEL_DEBUG, format_view(fmt.get()), fmt::make_format_args(args...));
    }

    template<typename... Args>
    // SAFETY: fmt checked args against the format string when this compiled, and they outlive the call.
    AU_UNSAFE auto info(fmt::format_string<Args...> fmt, AU_NULL_TERMINATED const Args &...args) -> void
    {
      log_impl(LEVEL_INFO, format_view(fmt.get()), fmt::make_format_args(args...));
    }

    template<typename... Args>
    // SAFETY: fmt checked args against the format string when this compiled, and they outlive the call.
    AU_UNSAFE auto warn(fmt::format_string<Args...> fmt, AU_NULL_TERMINATED const Args &...args) -> void
    {
      log_impl(LEVEL_WARN, format_view(fmt.get()), fmt::make_format_args(args...));
    }

    template<typename... Args>
    // SAFETY: fmt checked args against the format string when this compiled, and they outlive the call.
    AU_UNSAFE auto error(fmt::format_string<Args...> fmt, AU_NULL_TERMINATED const Args &...args) -> void
    {
      log_impl(LEVEL_ERROR, format_view(fmt.get()), fmt::make_format_args(args...));
    }

public:
    // The mutex must exist until the program ends.
    explicit Logger(RawMutex &AU_IN(static) logger_mutex);

    // Null turns this thread's logging off.
    auto set_log_handler(LogHandler_FuncT handler) -> void
    {
      m_handler = handler;
    }

    auto reset_log_handler() -> void
    {
      m_handler = default_handler;
    }

private:
    // SAFETY: a fmt::string_view points at that many chars, and callers only use the result while they exist.
    AU_UNSAFE static auto format_view(fmt::string_view fmt) -> StringView
    {
      return StringView(fmt.data(), fmt.size());
    }

    auto log_impl(ELevel level, StringView fmt, fmt::format_args args) -> void;
    static auto default_handler(const char *msg, ELevel level) -> void;

    // SAFETY: only locked, which threads may do at the same time.
    AU_UNSAFE RawMutex &AU_IN(static) m_logger_mutex_ref;
    LogHandler_FuncT m_handler{default_handler};
  };
} // namespace au

export namespace au::auxid
{
  AUXID_API auto initialize_main_thread() -> void;
  AUXID_API auto terminate_main_thread() -> void;
  AUXID_API auto initialize_worker_thread() -> void;
  AUXID_API auto terminate_worker_thread() -> void;

  struct MainThreadGuard
  {
    MainThreadGuard()
    {
      initialize_main_thread();
    }

    ~MainThreadGuard()
    {
      terminate_main_thread();
    }
  };

  struct WorkerThreadGuard
  {
    WorkerThreadGuard()
    {
      initialize_worker_thread();
    }

    ~WorkerThreadGuard()
    {
      terminate_worker_thread();
    }
  };

  AUXID_API auto is_main_thread() -> bool;
  AUXID_API auto is_thread_initialized() -> bool;
  // The logger outlives the guard, so that a kept reference stays valid. Another thread must not use it.
  AUXID_API auto get_thread_logger() -> Logger &AU_IN(static);
} // namespace au::auxid

export namespace au::detail
{
  using ThreadEntry_FuncT = void (*)(void *);

  struct NativeThread
  {
    // Win32 HANDLE or pthread_t, opaque to callers.
    // SAFETY: names a thread, and nobody follows it.
    AU_UNSAFE void *AU_IN(static) handle = nullptr;
    u64 id = 0;
  };

  // Spawn failure (resource exhaustion, thread limits) is a genuinely
  // recoverable condition, so it surfaces as a real Err — std::thread cannot
  // deliver that under -fno-exceptions (its constructor reports failure by
  // exception only), which is why the backend is native.
  AU_NEEDS_TRUSTED("arg is what entry needs, and stays valid until the thread has read it")
  AUXID_API auto spawn_native_thread(ThreadEntry_FuncT entry, void *arg) -> Result<NativeThread>;
  AU_NEEDS_TRUSTED("thread came from spawn_native_thread, and nobody joined a copy of it")
  AUXID_API auto join_native_thread(NativeThread &thread) -> void;
  AUXID_API auto current_native_thread_id() noexcept -> u64;
} // namespace au::detail

export namespace au
{
  template<bool JoinOnDestroy>
  class AU_SEND("any thread may join another") AU_SYNC("const functions only read the handle") ThreadT
  {
public:
    using ThreadID = u64;

    template<typename F, typename... Args>
    // SAFETY: the thread owns its copies of f and args. Every call is checked: they may go to another thread, and
    // borrow nothing that could end before it does. Only the thread frees them, or this function if none starts.
    AU_UNSAFE static auto create(AU_NEEDS_SEND F AU_IN(static) && f, AU_NEEDS_SEND Args AU_IN(static) && ...args)
        -> Result<ThreadT>
    {
      struct AU_TRUSTED("the thread owns it, and create() lets nothing in that could end before") Invoker
      {
        std::decay_t<F> func;
        std::tuple<std::decay_t<Args>...> tup;
      };

      memory::HeapAllocator heap{};
      void *mem = heap.alloc(sizeof(Invoker), alignof(Invoker));
      Invoker *invoker = au::construct_at(static_cast<Invoker *>(mem),
                                          Invoker{std::forward<F>(f), std::make_tuple(std::forward<Args>(args)...)});

      const auto entry = +[](void *raw) {
        auxid::WorkerThreadGuard _guard;
        auto *inv = static_cast<Invoker *>(raw);
        std::apply(std::move(inv->func), std::move(inv->tup));
        au::destroy_at(inv);
        memory::HeapAllocator::free(inv, sizeof(Invoker), alignof(Invoker));
      };

      auto native = detail::spawn_native_thread(entry, invoker);
      if (native.is_err())
      {
        au::destroy_at(invoker);
        heap.free(invoker, sizeof(Invoker), alignof(Invoker));
        return fail(std::move(native.unwrap_err()));
      }
      return ThreadT(native.unwrap());
    }

    static auto get_calling_thread_id() noexcept -> ThreadID
    {
      return detail::current_native_thread_id();
    }

    ThreadT() noexcept = default;

    ThreadT(const ThreadT &) = delete;
    auto operator=(const ThreadT &) -> ThreadT & = delete;

    ThreadT(ThreadT &&other) noexcept : m_native(other.m_native)
    {
      other.m_native = detail::NativeThread{};
    }

    auto operator=(ThreadT &&other) noexcept -> ThreadT &
    {
      if (this != &other)
      {
        if (joinable())
        {
          if constexpr (JoinOnDestroy)
            join();
          else
            panic("ThreadT move-assigned over a still-joinable thread");
        }
        m_native = other.m_native;
        other.m_native = detail::NativeThread{};
      }
      return *this;
    }

    ~ThreadT()
    {
      if (joinable())
      {
        if constexpr (JoinOnDestroy)
          join();
        else
          panic("ThreadT destroyed while still joinable (use JThread or call join())");
      }
    }

    [[nodiscard]] auto joinable() const noexcept -> bool
    {
      return m_native.handle != nullptr;
    }

    auto join() -> void
    {
      if (joinable())
      {
        // SAFETY: create() started it, and moving takes it away from the other object.
        AU_UNSAFE detail::join_native_thread(m_native);
      }
    }

    [[nodiscard]] auto get_id() const noexcept -> ThreadID
    {
      return m_native.id;
    }

private:
    explicit ThreadT(detail::NativeThread native) noexcept : m_native(native)
    {
    }

    detail::NativeThread m_native{};
  };

  using Thread = ThreadT<false>;
  using JThread = ThreadT<true>;
} // namespace au
