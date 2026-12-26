// auxid: trust-level 1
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
#include <auxid_win32.hpp>

#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <auxid/format.hpp>
#include <string_view>

#if AU_PLATFORM_WINDOWS
#  include <crtdbg.h>
#else
#  include <pthread.h>
#endif

#if !defined(AUXID_USE_SYSTEM_MALLOC)
#  include <rpmalloc/rpmalloc.h>
#endif

module auxid.thread;

import auxid.memory;

// Win32/CRT entry points come from <auxid_win32.hpp> — the shared manual
// prototypes; <windows.h> is banned from module-unit global fragments.

namespace au::detail
{
  namespace
  {
    struct AU_TRUSTED("what arg leads to is up to the function that is started") EntryBaton
    {
      ThreadEntry_FuncT entry;
      void *arg;
    };

    AU_NEEDS_TRUSTED("arg is what entry needs")

    auto alloc_baton(ThreadEntry_FuncT entry, void *arg) -> EntryBaton *
    {
      // SAFETY: alloc never returns null, and the size and alignment are those of EntryBaton.
      AU_UNSAFE auto *baton =
          static_cast<EntryBaton *>(memory::HeapAllocator::alloc(sizeof(EntryBaton), alignof(EntryBaton)));
      // SAFETY: the block just allocated; assigning starts the lifetime of these trivial members.
      AU_UNSAFE
      {
        baton->entry = entry;
        baton->arg = arg;
      }
      return baton;
    }

    // Runs on the NEW thread, before any guard exists — safe because of the
    // HeapAllocator foreign-thread guarantee (D-006).
    AU_NEEDS_TRUSTED("raw came from alloc_baton, and is used once")

    auto consume_baton(void *raw) -> EntryBaton
    {
      // SAFETY: raw is the baton from alloc_baton, passed through the OS unchanged.
      AU_UNSAFE auto *baton = static_cast<EntryBaton *>(raw);
      // SAFETY: only this thread holds the baton now, and it is freed after the copy.
      AU_UNSAFE const EntryBaton local = *baton;
      // SAFETY: as above.
      AU_UNSAFE memory::HeapAllocator::free(baton, sizeof(EntryBaton), alignof(EntryBaton));
      return local;
    }

#if AU_PLATFORM_WINDOWS
    auto __stdcall thread_entry_adapter(void *raw) -> unsigned
    {
      // SAFETY: the thread starts with the baton as its argument.
      AU_UNSAFE const EntryBaton baton = consume_baton(raw);
      const auto entry = baton.entry;
      if (entry != nullptr)
        entry(baton.arg);
      return 0;
    }
#else
    auto thread_entry_adapter(void *raw) -> void *
    {
      // SAFETY: the thread starts with the baton as its argument.
      AU_UNSAFE const EntryBaton baton = consume_baton(raw);
      const auto entry = baton.entry;
      if (entry != nullptr)
        entry(baton.arg);
      return nullptr;
    }
#endif
  } // namespace

#if AU_PLATFORM_WINDOWS

  AUXID_API auto spawn_native_thread(ThreadEntry_FuncT entry, void *arg) -> Result<NativeThread>
  {
    // SAFETY: the caller promises the same.
    AU_UNSAFE EntryBaton *baton = alloc_baton(entry, arg);

    unsigned int thread_id = 0;
    // SAFETY: the adapter has the required signature and takes over baton, unless the call fails.
    AU_UNSAFE const unsigned long long handle =
        ::_beginthreadex(nullptr, 0, &thread_entry_adapter, baton, 0, &thread_id);
    if (handle == 0)
    {
      // SAFETY: errno is this thread's own.
      AU_UNSAFE const int spawn_errno = errno;
      // SAFETY: no thread started, so nothing else has the baton.
      AU_UNSAFE memory::HeapAllocator::free(baton, sizeof(EntryBaton), alignof(EntryBaton));
      return fail(Error(ErrorDomain::Os, spawn_errno, String("thread spawn failed (_beginthreadex)")));
    }

    // SAFETY: _beginthreadex returns a HANDLE as an integer; it is only passed back to the OS.
    AU_UNSAFE return NativeThread{reinterpret_cast<void *>(handle), static_cast<u64>(thread_id)};
  }

  AUXID_API auto join_native_thread(NativeThread &thread) -> void
  {
    constexpr unsigned long K_WAIT_INFINITE = 0xFFFFFFFFul;
    // SAFETY: thread.handle is a joinable thread's handle; it is closed once, because thread is reset below.
    AU_UNSAFE
    {
      ::WaitForSingleObject(thread.handle, K_WAIT_INFINITE);
      ::CloseHandle(thread.handle);
    }
    thread = NativeThread{};
  }

  AUXID_API auto current_native_thread_id() noexcept -> u64
  {
    // SAFETY: only asks for a number.
    AU_UNSAFE return static_cast<u64>(::GetCurrentThreadId());
  }

#else

  // SAFETY: the adapter has the required signature and takes over baton, unless the call fails. pthread_t is an integer
  // or a pointer, no wider than a pointer; the handle is only turned back into a pthread_t.
  AU_UNSAFE static auto start_pthread(EntryBaton *baton, NativeThread &thread) -> int
  {
    pthread_t handle{};
    const int rc = ::pthread_create(&handle, nullptr, &thread_entry_adapter, baton);
    if (rc == 0)
      thread = NativeThread{reinterpret_cast<void *>(handle),
                            static_cast<u64>(reinterpret_cast<std::uintptr_t>(reinterpret_cast<void *>(handle)))};
    return rc;
  }

  AUXID_API auto spawn_native_thread(ThreadEntry_FuncT entry, void *arg) -> Result<NativeThread>
  {
    // SAFETY: the caller promises the same.
    AU_UNSAFE EntryBaton *baton = alloc_baton(entry, arg);

    NativeThread thread{};
    // SAFETY: baton is a new baton, which nothing else uses.
    AU_UNSAFE const int rc = start_pthread(baton, thread);
    if (rc != 0)
    {
      // SAFETY: no thread started, so nothing else has the baton.
      AU_UNSAFE memory::HeapAllocator::free(baton, sizeof(EntryBaton), alignof(EntryBaton));
      return fail(Error(ErrorDomain::Os, rc, String("thread spawn failed (pthread_create)")));
    }
    return thread;
  }

  AUXID_API auto join_native_thread(NativeThread &thread) -> void
  {
    // SAFETY: the handle came from pthread_create; it is joined once, because thread is reset below.
    AU_UNSAFE ::pthread_join(reinterpret_cast<pthread_t>(thread.handle), nullptr);
    thread = NativeThread{};
  }

  AUXID_API auto current_native_thread_id() noexcept -> u64
  {
    // SAFETY: as in spawn_native_thread; the result is only an ID.
    AU_UNSAFE return static_cast<u64>(reinterpret_cast<std::uintptr_t>(reinterpret_cast<void *>(::pthread_self())));
  }

#endif
} // namespace au::detail

namespace au::auxid
{
  struct ThreadData
  {
    i32 init_counter{};
    memory::Box<Logger> logger;
  };

#if !defined(AUXID_USE_SYSTEM_MALLOC)
  struct RpmallocLifetime
  {
    RpmallocLifetime() noexcept
    {
      // SAFETY: a null memory interface selects the default one.
      AU_UNSAFE rpmalloc_initialize(nullptr);
    }

    ~RpmallocLifetime()
    {
      // SAFETY: State destroys this last, so no block is used after it.
      AU_UNSAFE rpmalloc_finalize();
    }

    RpmallocLifetime(const RpmallocLifetime &) = delete;
    auto operator=(const RpmallocLifetime &) -> RpmallocLifetime & = delete;
  };
#endif

  struct State
  {
#if !defined(AUXID_USE_SYSTEM_MALLOC)
    RpmallocLifetime rpmalloc_lifetime{};
#endif
    RawMutex logger_mutex{};
    // Guards main_thread_id and thread_data: worker guards run on their own
    // threads, so the registry is touched concurrently.
    RawMutex registry_mutex{};
    Thread::ThreadID main_thread_id{};
    HashMap<Thread::ThreadID, ThreadData> thread_data{};
  };

  // SAFETY: made on first use, by one thread. Its registry is only used under registry_mutex.
  AU_UNSAFE static auto get_state() -> State &AU_IN(static)
  {
    static State s_state{};
    return s_state;
  }

  // Keeps the logger an earlier guard with this thread ID left behind, because references to it may still exist.
  static auto start_logger(ThreadData &data, RawMutex &logger_mutex) -> void
  {
    if (data.logger)
      data.logger->reset_log_handler();
    else
      data.logger = memory::make_box<Logger>(logger_mutex);
  }

  AUXID_API auto initialize_main_thread() -> void
  {
#if AU_PLATFORM_WINDOWS
    // In a debug build, a failed check of the C library opens a window and waits until somebody closes it. An agent or
    // a build server would wait forever, so it goes to stderr. This is only here because it changes the whole process:
    // a library must not do it to the program that uses it.
    // SAFETY: only changes a flag of the C library.
    AU_UNSAFE ::_set_abort_behavior(0, _WRITE_ABORT_MSG);
#  if defined(_DEBUG)
    const int kinds[] = {_CRT_ERROR, _CRT_ASSERT};
    for (const int kind : kinds)
    {
      // SAFETY: both kinds exist, and so does the file.
      AU_UNSAFE
      {
        ::_CrtSetReportMode(kind, _CRTDBG_MODE_FILE | _CRTDBG_MODE_DEBUG);
        ::_CrtSetReportFile(kind, _CRTDBG_FILE_STDERR);
      }
    }
#  endif
#endif

    auto &state = get_state();
    const auto thread_id = Thread::get_calling_thread_id();

    LockGuard<RawMutex> lock(state.registry_mutex);
    auto &data = state.thread_data[thread_id];
    data.init_counter++;
    if (data.init_counter > 1)
      return;

    state.main_thread_id = thread_id;
    start_logger(data, state.logger_mutex);
  }

  AUXID_API auto terminate_main_thread() -> void
  {
    auto &state = get_state();
    const auto thread_id = Thread::get_calling_thread_id();

    LockGuard<RawMutex> lock(state.registry_mutex);
    auto &data = state.thread_data[thread_id];
    data.init_counter--;
  }

  AUXID_API auto initialize_worker_thread() -> void
  {
#if !defined(AUXID_USE_SYSTEM_MALLOC)
    // Before any allocation on this thread — the registry work below
    // allocates. (Lazy init would also cover it; explicit is the normal path.)
    // SAFETY: may run more than once on a thread.
    AU_UNSAFE rpmalloc_thread_initialize();
#endif

    auto &state = get_state();
    const auto thread_id = Thread::get_calling_thread_id();

    LockGuard<RawMutex> lock(state.registry_mutex);
    auto &data = state.thread_data[thread_id];
    data.init_counter++;
    if (data.init_counter > 1)
      return;

    start_logger(data, state.logger_mutex);
  }

  AUXID_API auto terminate_worker_thread() -> void
  {
    auto &state = get_state();
    const auto thread_id = Thread::get_calling_thread_id();

    {
      LockGuard<RawMutex> lock(state.registry_mutex);
      auto &data = state.thread_data[thread_id];
      data.init_counter--;
      if (data.init_counter > 0)
        return;
    }

#if !defined(AUXID_USE_SYSTEM_MALLOC)
    // SAFETY: the next allocation on this thread sets it up again.
    AU_UNSAFE rpmalloc_thread_finalize();
#endif
  }

  AUXID_API auto is_main_thread() -> bool
  {
    auto &state = get_state();
    LockGuard<RawMutex> lock(state.registry_mutex);
    return state.main_thread_id == Thread::get_calling_thread_id();
  }

  AUXID_API auto is_thread_initialized() -> bool
  {
    auto &state = get_state();
    LockGuard<RawMutex> lock(state.registry_mutex);
    const auto *data = state.thread_data.find(Thread::get_calling_thread_id());
    // SAFETY: find returns null or an entry that stays put while the registry is locked.
    AU_UNSAFE return data != nullptr && data->init_counter > 0;
  }

  // SAFETY: find returns null or an entry that stays put while the registry is locked. The Logger is in its own
  // allocation, which is kept until the program ends, and only this thread uses it.
  AU_UNSAFE AUXID_API auto get_thread_logger() -> Logger &AU_IN(static)
  {
    auto &state = get_state();
    LockGuard<RawMutex> lock(state.registry_mutex);
    auto *data = state.thread_data.find(Thread::get_calling_thread_id());
    if (data == nullptr || data->init_counter <= 0 || !data->logger)
      panic("get_thread_logger() on a thread with no guard (foreign threads have no logger)");
    return *data->logger;
  }
} // namespace au::auxid

namespace au
{
#define CC_RESET "\033[0m"
#define CC_RED "\033[31m"
#define CC_GREEN "\033[32m"
#define CC_YELLOW "\033[33m"
#define CC_BLUE "\033[34m"
#define CC_MAGENTA "\033[35m"
#define CC_CYAN "\033[36m"

  // SAFETY: only locked, which threads may do at the same time.
  AU_UNSAFE AUXID_API Logger::Logger(RawMutex &AU_IN(static) logger_mutex) : m_logger_mutex_ref(logger_mutex)
  {
  }

  // SAFETY: args belong to the caller's line, and fmt checks them against the text. The mutex is part of the
  // program-wide state. Holding it keeps lines of other threads apart.
  AU_UNSAFE AUXID_API auto Logger::log_impl(ELevel level, StringView fmt, fmt::format_args args) -> void
  {
    const auto msg = String::vformat(fmt, args);
    const auto handler = m_handler;
    if (handler == nullptr)
      return;
    LockGuard<RawMutex> lock(m_logger_mutex_ref);
    handler(msg.c_str(), level);
  }

  AUXID_API auto Logger::default_handler(const char *msg, ELevel level) -> void
  {
    StringView prefix;
    switch (level)
    {
    case LEVEL_TRACE:
      prefix = CC_RESET "[TRCE]: ";
      break;
    case LEVEL_DEBUG:
      prefix = CC_CYAN "[DBUG]: ";
      break;
    case LEVEL_INFO:
      prefix = CC_GREEN "[INFO]: ";
      break;
    case LEVEL_WARN:
      prefix = CC_YELLOW "[WARN]: ";
      break;
    case LEVEL_ERROR:
      prefix = CC_RED "[EROR]: ";
      break;
    }
    if (prefix.empty())
      return;

    // One write per line, so lines from other writers do not land inside it.
    // SAFETY: the logger passes null-terminated text.
    AU_UNSAFE const StringView text(msg);
    const StringView suffix(CC_RESET "\n");
    String line;
    line.reserve(prefix.size() + text.size() + suffix.size());
    line.append(prefix);
    line.append(text);
    line.append(suffix);
    // SAFETY: the chars and the length of one string.
    AU_UNSAFE detail::write_stdout(std::string_view(line.data(), line.size()));
  }
} // namespace au
