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
#include <concepts>
#include <cstddef>
#include <memory>
#include <span>
#include <type_traits>
#include <utility>

// Three heap backends: the environment's hooks (libauxid-core), the C library's malloc
// (AUXID_USE_SYSTEM_MALLOC, which WASM uses), or rpmalloc (the default).
#if AUXID_FREESTANDING
#  include <auxid/freestanding.hpp>
#elif defined(AUXID_USE_SYSTEM_MALLOC)
#  include <cstdlib>
#  if defined(_WIN32)
#    include <malloc.h>
#  endif
#else
#  include <rpmalloc/rpmalloc.h>
#endif

export module auxid.memory;

export import auxid.core;

export namespace au::memory
{
  struct HeapAllocator;

  // Containers write to whatever memory an allocator gives them, and nothing checks that. So every allocator
  // derives from this class, which only trusted code can build.
  class AllocatorBase
  {
protected:
    AU_NEEDS_TRUSTED("each block has the size and alignment asked for, overlaps no other, and lives until it is freed")

    constexpr AllocatorBase() noexcept
    {
    }
  };

  // The functions are const, because several containers use one allocator at the same time.
  template<typename T>
  concept AllocatorType =
      std::derived_from<T, AllocatorBase> && requires(const T &v, void *ptr, usize size, usize align) {
        { v.alloc(size) } -> std::same_as<void *>;
        { v.alloc(size, align) } -> std::same_as<void *>;
        { v.realloc(ptr, size, size, align) } -> std::same_as<void *>;
        { v.free(ptr, size, align) } -> std::same_as<void>;
      };

  // An allocator that can say that it has no memory left, instead of ending the program. The try_ functions of the
  // containers need one.
  template<typename T>
  concept FallibleAllocator = AllocatorType<T> && requires(T v, usize size, usize align) {
    { v.try_alloc(size, align) } -> std::same_as<void *>;
  };

  // An allocator that containers may hold by value and copy freely: every copy
  // must allocate from the same place. Stateless allocators (HeapAllocator)
  // qualify directly; stateful ones such as ArenaAllocator are non-copyable and
  // are shared through an AllocatorRef handle instead. Containers, the std
  // adapter, Box and Arc all take an AllocatorHandle.
  template<typename T>
  concept AllocatorHandle = AllocatorType<T> && std::copy_constructible<T>;

  // A stateful allocator passed directly instead of through an AllocatorRef.
  template<typename T>
  concept UnsharedAllocator = AllocatorType<std::remove_cvref_t<T>> && !AllocatorHandle<std::remove_cvref_t<T>>;

  namespace detail
  {
    template<typename... Args> inline constexpr bool LEADS_WITH_UNSHARED_ALLOCATOR = false;

    template<typename First, typename... Rest>
    inline constexpr bool LEADS_WITH_UNSHARED_ALLOCATOR<First, Rest...> = UnsharedAllocator<First>;
  } // namespace detail

  // Satisfied unless the first argument is an UnsharedAllocator. The make_*
  // overloads that take no allocator require this, so make_box<T>(arena) is an
  // error instead of a heap allocation that passes the arena to T.
  template<typename... Args>
  concept NoLeadingUnsharedAllocator = !detail::LEADS_WITH_UNSHARED_ALLOCATOR<Args...>;

  // True when memory from one handle may be freed or reused through the other.
  // Handles that cannot be compared are assumed to differ.
  template<AllocatorHandle A> [[nodiscard]] constexpr auto same_allocator(const A &a, const A &b) noexcept -> bool
  {
    if constexpr (std::is_empty_v<A>)
      return true;
    else if constexpr (std::equality_comparable<A>)
      return a == b;
    else
      return false;
  }

#if !AUXID_FREESTANDING
  namespace detail
  {
    // A std::vector cannot say that there is no memory. So try_reserve gets the block first, leaves it here, and the
    // allocator hands it out in the reserve() that follows on the same thread.
    struct ReadyBlock
    {
      usize address = 0; // Of a block that nobody else has, or 0.
      usize size = 0;
      usize align = 0;
    };

    // SAFETY: only the two functions below use it, and each thread has its own.
    AU_UNSAFE inline constinit thread_local ReadyBlock t_ready{};

    // Null if there is none of exactly this kind.
    AU_TRUSTED("The caller gets the block, and it is not here any more")

    [[nodiscard]] inline auto take_ready(usize size, usize align) noexcept -> void *
    {
      if (t_ready.address == 0 || t_ready.size != size || t_ready.align != align) [[likely]]
        return nullptr;
      return reinterpret_cast<void *>(std::exchange(t_ready.address, 0));
    }

    // Like vec.reserve(count) for a larger count than its capacity, but returns false if there is no memory.
    template<typename V>
    AU_TRUSTED("The block has the size and alignment that reserve() asks its allocator for, and goes to it or back")
    [[nodiscard]] auto reserve_or_fail(V &vec, usize count) -> bool
    {
      using T = typename V::value_type;
      const usize bytes = count * sizeof(T);
      void *block = vec.get_allocator().inner().try_alloc(bytes, alignof(T));
      if (block == nullptr)
        return false;
      t_ready = {reinterpret_cast<usize>(block), bytes, alignof(T)};
      vec.reserve(count);
      if (void *left = take_ready(bytes, alignof(T)))
        vec.get_allocator().inner().free(left, bytes, alignof(T));
      return true;
    }
  } // namespace detail
#endif

  template<typename T, AllocatorHandle A = HeapAllocator>
  class AU_SEND("only has its allocator", send) AU_SYNC("const functions only read", sync) StdAllocatorAdapter
  {
public:
    using value_type = T;
    using size_type = std::size_t;
    using difference_type = std::ptrdiff_t;

    using propagate_on_container_copy_assignment = std::true_type;
    using propagate_on_container_move_assignment = std::true_type;
    using propagate_on_container_swap = std::true_type;
    using is_always_equal = std::bool_constant<std::is_empty_v<A>>;

    constexpr StdAllocatorAdapter() noexcept
      requires std::default_initializable<A>
    = default;

    // Implicit, so a Vec can be built straight from a handle: Vec<T, A> v(handle).
    // SAFETY: handles to one allocator may be copied, and free nothing themselves.
    AU_UNSAFE AU_IMPLICIT constexpr StdAllocatorAdapter(A alloc) noexcept : m_alloc(alloc)
    {
    }

    template<typename U>
    // SAFETY: handles to one allocator may be copied, and free nothing themselves.
    AU_UNSAFE AU_IMPLICIT constexpr StdAllocatorAdapter(const StdAllocatorAdapter<U, A> &other) noexcept
        : m_alloc(other.inner())
    {
    }

    // SAFETY: handles to one allocator may be copied, and free nothing themselves.
    AU_UNSAFE [[nodiscard]] constexpr auto select_on_container_copy_construction() const noexcept -> StdAllocatorAdapter
    {
      return *this;
    }

    [[nodiscard]] constexpr auto allocate(size_type n) -> T *
    {
#if !AUXID_FREESTANDING // Without the hosted library, there is no std::allocator.
      // SAFETY: the memory is not tied to the std::allocator. While compiling, no other can make any.
      AU_UNSAFE if (std::is_constant_evaluated()) return std::allocator<T>().allocate(n);
#endif
      if (n > (static_cast<size_type>(-1) / sizeof(T)))
        panic_at("StdAllocatorAdapter::allocate: byte count overflows", __FILE__, __LINE__);
#if !AUXID_FREESTANDING
      // SAFETY: try_reserve made the block for this call, with this size and alignment.
      AU_UNSAFE if (void *ready = detail::take_ready(n * sizeof(T), alignof(T))) return static_cast<T *>(ready);
#endif
      // SAFETY: the block has the size and alignment for n objects of T; building them is the container's job.
      AU_UNSAFE return static_cast<T *>(m_alloc.alloc(n * sizeof(T), alignof(T)));
    }

    AU_NEEDS_TRUSTED("p is a block for n objects from this allocator, and holds none")

    constexpr auto deallocate(T *p, size_type n) noexcept -> void
    {
#if !AUXID_FREESTANDING
      if (std::is_constant_evaluated())
      {
        // SAFETY: allocate() made the block, with this size.
        AU_UNSAFE std::allocator<T>().deallocate(p, n);
        return;
      }
#endif
      // SAFETY: allocate() made the block, with this size and alignment.
      AU_UNSAFE m_alloc.free(p, n * sizeof(T), alignof(T));
    }

    template<typename U> [[nodiscard]] auto operator==(const StdAllocatorAdapter<U, A> &other) const noexcept -> bool
    {
      if constexpr (std::is_empty_v<A>)
        return true;
      else
        return m_alloc == other.inner();
    }

    [[nodiscard]] auto inner() const noexcept -> const A &
    {
      return m_alloc;
    }

private:
    AUXID_NO_UNIQUE_ADDRESS A m_alloc{};
  };
} // namespace au::memory

export namespace au::memory
{
#if !AUXID_FREESTANDING && !defined(AUXID_USE_SYSTEM_MALLOC)
  inline constexpr usize RPMALLOC_NATURAL_ALIGN = 16;
#endif

  // Foreign-thread guarantee (D-006): allocation is safe from ANY thread,
  // including threads the Auxid thread guards never touched (web-engine
  // callbacks, OS thread-pool completions, third-party library threads).
  // rpmalloc lazily creates the calling thread's heap on first allocation and
  // finalizes it via an FLS/pthread-key destructor on thread exit; frees of
  // blocks owned by another thread's heap are routed through atomic deferred
  // lists. The thread guards remain the normal path — they also own the
  // per-thread logger — lazy init is the safety net, not the design.
  // The heap sets itself up on first use, on any thread. MainThreadGuard only does it earlier.
  //
  // HeapAllocator has no state and every member is static, so call it directly:
  // HeapAllocator::alloc(n) and HeapAllocator::free(p). An instance (HeapAllocator{})
  // is only needed where code takes an allocator object, such as containers or make_box.
  //
  // In libauxid-core every call goes to the auxid_heap_* hooks the environment provides
  // (<auxid/freestanding.hpp>), and the foreign-thread guarantee above is the hooks' to give.
  struct AU_SEND("no members, and any thread may free") AU_SYNC("no members, and any thread may allocate")
      HeapAllocator final : AllocatorBase
  {
    // SAFETY: rpmalloc, malloc or the hooks of the environment keep this promise.
    AU_UNSAFE constexpr HeapAllocator() noexcept
    {
    }

#if AUXID_FREESTANDING || defined(AUXID_USE_SYSTEM_MALLOC)
    static constexpr usize natural_align = alignof(std::max_align_t);
#else
    static constexpr usize natural_align = RPMALLOC_NATURAL_ALIGN;
#endif

#if AUXID_FREESTANDING
    [[nodiscard]] static inline auto try_alloc(usize size, usize align) -> void *
    {
      // SAFETY: the environment's allocator, which returns null on failure.
      AU_UNSAFE return ::auxid_heap_alloc(size, align < natural_align ? natural_align : align);
    }

    [[nodiscard]] static inline auto try_alloc(usize size) -> void *
    {
      return try_alloc(size, natural_align);
    }

    [[nodiscard]] static inline auto alloc(usize size, usize align) -> void *
    {
      void *p = try_alloc(size, align);
      if (!p)
        panic_at("HeapAllocator::alloc: out of memory", __FILE__, __LINE__);
      return p;
    }

    [[nodiscard]] static inline auto alloc(usize size) -> void *
    {
      return alloc(size, natural_align);
    }

    // Like realloc, but returns null if there is no memory. The old block is unchanged then.
    AU_NEEDS_TRUSTED("ptr is null, or a block of old_size bytes from this allocator")

    [[nodiscard]] static inline auto try_realloc(void *ptr, usize old_size, usize new_size, usize align) -> void *
    {
      // SAFETY: ptr came from this allocator, or is null.
      AU_UNSAFE return ::auxid_heap_realloc(ptr, old_size, new_size, align < natural_align ? natural_align : align);
    }

    AU_NEEDS_TRUSTED("ptr is null, or a block of old_size bytes from this allocator")

    [[nodiscard]] static inline auto realloc(void *ptr, usize old_size, usize new_size, usize align) -> void *
    {
      // SAFETY: the caller keeps the promise above.
      AU_UNSAFE void *p = try_realloc(ptr, old_size, new_size, align);
      if (!p)
        panic_at("HeapAllocator::realloc: out of memory", __FILE__, __LINE__);
      // SAFETY: the resized block, which belongs to the caller.
      AU_UNSAFE return p;
    }

    AU_NEEDS_TRUSTED("ptr is null, or a block from this allocator that nobody uses again")

    static inline auto free(void *ptr, usize size, usize align) -> void
    {
      // SAFETY: ptr came from this allocator, or is null.
      AU_UNSAFE ::auxid_heap_free(ptr, size, align < natural_align ? natural_align : align);
    }
#elif defined(AUXID_USE_SYSTEM_MALLOC)
private:
    static constexpr usize SYSTEM_MALLOC_NATURAL_ALIGN = alignof(std::max_align_t);

    [[nodiscard]] static inline auto sys_aligned_alloc(usize size, usize align) -> void *
    {
#  if defined(_WIN32)
      // SAFETY: released with _aligned_free.
      AU_UNSAFE return ::_aligned_malloc(size, align);
#  else
      if (size > static_cast<usize>(-1) - align)
        return nullptr;
      const usize aligned_size = (size + align - 1) & ~(align - 1);
      // SAFETY: the size is a multiple of the alignment, as required; released with std::free.
      AU_UNSAFE return std::aligned_alloc(align, aligned_size);
#  endif
    }

    static inline auto sys_aligned_free(void *ptr) -> void
    {
#  if defined(_WIN32)
      // SAFETY: ptr came from _aligned_malloc, or is null.
      AU_UNSAFE ::_aligned_free(ptr);
#  else
      // SAFETY: ptr came from std::aligned_alloc, or is null.
      AU_UNSAFE std::free(ptr);
#  endif
    }

public:
    [[nodiscard]] static inline auto alloc(usize size) -> void *
    {
      // SAFETY: released with std::free or std::realloc; null is handled below.
      AU_UNSAFE void *p = std::malloc(size);
      if (!p)
        panic_at("HeapAllocator::alloc: out of memory", __FILE__, __LINE__);
      return p;
    }

    [[nodiscard]] static inline auto alloc(usize size, usize align) -> void *
    {
      if (align <= SYSTEM_MALLOC_NATURAL_ALIGN)
        return alloc(size);
      void *p = sys_aligned_alloc(size, align);
      if (!p)
        panic_at("HeapAllocator::alloc: out of memory", __FILE__, __LINE__);
      return p;
    }

    [[nodiscard]] static inline auto try_alloc(usize size) -> void *
    {
      // SAFETY: released with std::free or std::realloc; the caller handles null.
      AU_UNSAFE return std::malloc(size);
    }

    [[nodiscard]] static inline auto try_alloc(usize size, usize align) -> void *
    {
      // SAFETY: released with std::free or std::realloc; the caller handles null.
      AU_UNSAFE if (align <= SYSTEM_MALLOC_NATURAL_ALIGN) return std::malloc(size);
      return sys_aligned_alloc(size, align);
    }

    // Like realloc, but returns null if there is no memory. The old block is unchanged then.
    AU_NEEDS_TRUSTED("ptr is null, or a block of old_size bytes from this allocator")

    [[nodiscard]] static inline auto try_realloc(void *ptr, usize old_size, usize new_size, usize align) -> void *
    {
      if (align <= SYSTEM_MALLOC_NATURAL_ALIGN)
      {
        // SAFETY: ptr came from std::malloc, because the alignment is not extended, or is null.
        AU_UNSAFE return std::realloc(ptr, new_size);
      }
      void *fresh = try_alloc(new_size, align);
      if (fresh && ptr)
      {
        // SAFETY: both blocks hold at least that many bytes, and fresh is a new block.
        AU_UNSAFE compiler::memcpy(fresh, ptr, old_size < new_size ? old_size : new_size);
        sys_aligned_free(ptr);
      }
      return fresh;
    }

    AU_NEEDS_TRUSTED("ptr is null, or a block of old_size bytes from this allocator")

    [[nodiscard]] static inline auto realloc(void *ptr, usize old_size, usize new_size, usize align) -> void *
    {
      // SAFETY: the caller keeps the promise above.
      AU_UNSAFE void *p = try_realloc(ptr, old_size, new_size, align);
      if (!p)
        panic_at("HeapAllocator::realloc: out of memory", __FILE__, __LINE__);
      // SAFETY: the resized block, which belongs to the caller.
      AU_UNSAFE return p;
    }

    AU_NEEDS_TRUSTED("ptr is null, or a block from this allocator that nobody uses again")

    static inline auto free(void *ptr, usize size, usize align) -> void
    {
      AU_UNUSED(size);
      // SAFETY: the same alignment chose std::malloc in alloc, or ptr is null.
      AU_UNSAFE if (align <= SYSTEM_MALLOC_NATURAL_ALIGN) std::free(ptr);
      else sys_aligned_free(ptr);
    }
#else
    [[nodiscard]] static inline auto alloc(usize size) -> void *
    {
      // SAFETY: rpmalloc sets itself up on first use and returns null on failure.
      AU_UNSAFE void *p = ::rpmalloc(size);
      if (!p)
        panic_at("HeapAllocator::alloc: out of memory", __FILE__, __LINE__);
      return p;
    }

    [[nodiscard]] static inline auto alloc(usize size, usize align) -> void *
    {
      // SAFETY: rpmalloc sets itself up on first use and returns null on failure.
      AU_UNSAFE void *p = (align <= RPMALLOC_NATURAL_ALIGN) ? ::rpmalloc(size) : ::rpaligned_alloc(align, size);
      if (!p)
        panic_at("HeapAllocator::alloc: out of memory", __FILE__, __LINE__);
      return p;
    }

    [[nodiscard]] static inline auto try_alloc(usize size) -> void *
    {
      // SAFETY: rpmalloc sets itself up on first use and returns null on failure.
      AU_UNSAFE return ::rpmalloc(size);
    }

    [[nodiscard]] static inline auto try_alloc(usize size, usize align) -> void *
    {
      // SAFETY: rpmalloc sets itself up on first use and returns null on failure.
      AU_UNSAFE return (align <= RPMALLOC_NATURAL_ALIGN) ? ::rpmalloc(size) : ::rpaligned_alloc(align, size);
    }

    // Like realloc, but returns null if there is no memory. The old block is unchanged then.
    AU_NEEDS_TRUSTED("ptr is null, or a block of old_size bytes from this allocator")

    [[nodiscard]] static inline auto try_realloc(void *ptr, usize old_size, usize new_size, usize align) -> void *
    {
      // SAFETY: ptr came from this allocator, or is null.
      AU_UNSAFE return ::rpaligned_realloc(ptr, align, new_size, old_size, 0);
    }

    AU_NEEDS_TRUSTED("ptr is null, or a block of old_size bytes from this allocator")

    [[nodiscard]] static inline auto realloc(void *ptr, usize old_size, usize new_size, usize align) -> void *
    {
      // SAFETY: the caller keeps the promise above.
      AU_UNSAFE void *p = try_realloc(ptr, old_size, new_size, align);
      if (!p)
        panic_at("HeapAllocator::realloc: out of memory", __FILE__, __LINE__);
      // SAFETY: the resized block, which belongs to the caller.
      AU_UNSAFE return p;
    }

    AU_NEEDS_TRUSTED("ptr is null, or a block from this allocator that nobody uses again")

    static inline auto free(void *ptr, usize size, usize align) -> void
    {
      AU_UNUSED(size);
      AU_UNUSED(align);
      // SAFETY: ptr came from this allocator, or is null.
      AU_UNSAFE ::rpfree(ptr);
    }
#endif

    // Frees a block from alloc(size), try_alloc(size), or realloc with natural alignment
    // (align <= natural_align): the heap counterpart of std::free. A block allocated with
    // a larger alignment must go back through free(ptr, size, align), because the system
    // allocator frees over-aligned blocks differently (_aligned_free on Windows).
    AU_NEEDS_TRUSTED("ptr is null, or a block from this allocator that nobody uses again")

    static inline auto free(void *ptr) -> void
    {
      // SAFETY: the caller keeps the promise above.
      AU_UNSAFE free(ptr, 0, natural_align);
    }
  };

  static_assert(AllocatorType<HeapAllocator>, "Allocator class must conform to AllocatorT");
} // namespace au::memory

export namespace au::memory
{
  // The bump state (buffer, length, offset) lives inside the arena, so the arena
  // is neither copyable nor movable: a copy would hand out memory the original
  // already handed out, and a move would detach every AllocatorRef bound to the
  // original. To give an arena to a container (Vec, BasicString, ...) or to
  // make_box / make_arc, pass AllocatorRef<ArenaAllocator>.
  //
  // Debug builds count the live AllocatorRef handles bound to the arena.
  // Resetting the arena (clear, init) or destroying it while a handle is alive
  // panics: a container holding the handle (even an empty one) could otherwise
  // hand out or keep memory that the reset arena will give away again. Handles
  // stored inside the arena's own buffer are not counted: objects built in the
  // arena may be dropped by a reset without running their destructors. The
  // count is atomic because handles, unlike the arena itself, may be copied and
  // destroyed on any thread. Release builds carry no count and AllocatorRef
  // stays a plain pointer.
#if !defined(NDEBUG)
  namespace detail
  {
    // Counts the handles of an arena, except those in its own buffer.
    class AU_SEND("the count is atomic") AU_SYNC("the count is atomic") HandleCount
    {
  public:
      auto watch(std::span<const u8> buffer) noexcept -> void
      {
        // SAFETY: the address is only compared.
        AU_UNSAFE m_base = reinterpret_cast<uintptr_t>(buffer.data());
        m_length = buffer.size();
      }

      [[nodiscard]] auto live() const noexcept -> usize
      {
        // SAFETY: the count is atomic.
        AU_UNSAFE return m_live.load(std::memory_order_acquire);
      }

  private:
      friend class HandleTicket;

      uintptr_t m_base = 0;
      usize m_length = 0;
      // SAFETY: atomic.
      AU_UNSAFE mutable std::atomic<usize> m_live{0};
    };

    // Part of a handle. Counts it for as long as it lives.
    class AU_LIFETIME(count) HandleTicket
    {
  public:
      AU_NEEDS_TRUSTED("handles is null, or outlives every copy of this ticket")

      explicit HandleTicket(const HandleCount *AU_IN(count) handles) noexcept : m_count(handles)
      {
        enter();
      }

      HandleTicket(const HandleTicket AU_IN(count) & other) noexcept : m_count(other.m_count)
      {
        enter();
      }

      auto operator=(const HandleTicket AU_IN(count) & other) noexcept -> HandleTicket AU_IN(count) &
      {
        if (m_count != other.m_count)
        {
          leave();
          m_count = other.m_count;
          enter();
        }
        return *this;
      }

      ~HandleTicket()
      {
        leave();
      }

  private:
      auto enter() noexcept -> void
      {
        m_counted = false;
        if (!m_count)
          return;
        // SAFETY: the address is only compared, and the count outlives this ticket.
        AU_UNSAFE
        {
          const uintptr_t self = reinterpret_cast<uintptr_t>(this);
          m_counted = self < m_count->m_base || self - m_count->m_base >= m_count->m_length;
          if (m_counted)
            m_count->m_live.fetch_add(1, std::memory_order_relaxed);
        }
      }

      auto leave() noexcept -> void
      {
        // SAFETY: the count outlives this ticket.
        AU_UNSAFE if (m_counted) m_count->m_live.fetch_sub(1, std::memory_order_release);
        m_counted = false;
      }

      // SAFETY: the constructor requires that it lives long enough.
      AU_UNSAFE const HandleCount *AU_IN(count) m_count;
      bool m_counted = false;
    };
  } // namespace detail
#endif

  class AU_LIFETIME(memory) ArenaAllocator final : public AllocatorBase
  {
public:
    // Empty: every allocation fails until init().
    // SAFETY: blocks lie in the buffer, one after the other, and clear() needs every handle to be gone.
    AU_UNSAFE ArenaAllocator() noexcept
    {
    }

    // Hands out memory from this buffer, which has to outlive the arena.
    // SAFETY: as above.
    AU_UNSAFE explicit ArenaAllocator(std::span<u8> AU_IN(memory) buffer) noexcept : m_buffer(buffer)
    {
#if !defined(NDEBUG)
      m_handles.watch(buffer);
#endif
    }

    ArenaAllocator(const ArenaAllocator &) = delete;
    auto operator=(const ArenaAllocator &) -> ArenaAllocator & = delete;
    ArenaAllocator(ArenaAllocator &&) = delete;
    auto operator=(ArenaAllocator &&) -> ArenaAllocator & = delete;

#if !defined(NDEBUG)
    ~ArenaAllocator()
    {
      if (debug_live_handles() != 0)
        panic_at("ArenaAllocator destroyed while AllocatorRef handles are still alive", __FILE__, __LINE__);
    }

    [[nodiscard]] auto debug_live_handles() const noexcept -> usize
    {
      return m_handles.live();
    }

    [[nodiscard]] auto debug_handles() const noexcept -> const detail::HandleCount &
    {
      return m_handles;
    }
#endif

    // Starts again with this buffer, which has to outlive the arena.
    auto init(std::span<u8> AU_IN(memory) buffer) -> void
    {
#if !defined(NDEBUG)
      if (debug_live_handles() != 0)
        panic_at("ArenaAllocator::init: AllocatorRef handles are still alive", __FILE__, __LINE__);
      m_handles.watch(buffer);
#endif
      m_buffer = std::move(buffer);
      set_used(0);
    }

    [[nodiscard]] inline auto alloc(usize size) const -> void *AU_IN(memory)
    {
      return alloc(size, 8);
    }

    [[nodiscard]] inline auto alloc(usize size, usize align) const -> void *AU_IN(memory)
    {
      void *p = try_alloc(size, align);
      if (!p)
        panic_at("ArenaAllocator::alloc: arena exhausted", __FILE__, __LINE__);
      return p;
    }

    [[nodiscard]] inline auto try_alloc(usize size) const -> void *AU_IN(memory)
    {
      return try_alloc(size, 8);
    }

    [[nodiscard]] inline auto try_alloc(usize size, usize align) const -> void *AU_IN(memory)
    {
      const usize taken = used();
      // SAFETY: the address is only used to compute the padding.
      AU_UNSAFE const uintptr_t next = reinterpret_cast<uintptr_t>(m_buffer.data()) + taken;
      const usize padding = (align - (next & (align - 1))) & (align - 1);
      const usize left = m_buffer.size() - taken;
      if (padding > left || size > left - padding)
        return nullptr;

      set_used(taken + padding + size);
      // SAFETY: the check above keeps this and the size bytes after it inside the buffer.
      AU_UNSAFE return m_buffer.data() + taken + padding;
    }

    // The most recent allocation ends exactly at the end of what is taken, so it grows or shrinks
    // in place when the buffer has room. Any other block shrinks in place (its
    // tail is not reclaimed) and is copied into a fresh allocation to grow; the
    // old block stays where it is (arenas never free individually). A block not
    // aligned to `align` is always copied. Panics on exhaustion, like alloc().
    AU_NEEDS_TRUSTED("ptr is null, or a block of old_size bytes from this allocator")

    [[nodiscard]] inline auto realloc(void *ptr, usize old_size, usize new_size, usize align) const
        -> void *AU_IN(memory)
    {
      if (!ptr)
        return alloc(new_size, align);

      // SAFETY: the addresses are only compared.
      AU_UNSAFE const uintptr_t base = reinterpret_cast<uintptr_t>(m_buffer.data());
      // SAFETY: the addresses are only compared.
      AU_UNSAFE const uintptr_t addr = reinterpret_cast<uintptr_t>(ptr);
      const bool is_last = addr >= base && addr + old_size == base + used();
      if ((addr & (align - 1)) == 0)
      {
        if (is_last)
        {
          const usize start = static_cast<usize>(addr - base);
          if (new_size <= m_buffer.size() - start)
          {
            set_used(start + new_size);
            // SAFETY: the same block, still inside the arena.
            AU_UNSAFE return ptr;
          }
        }
        else if (new_size <= old_size)
        {
          // SAFETY: the same block, still inside the arena.
          AU_UNSAFE return ptr;
        }
      }

      void *fresh = alloc(new_size, align);
      // SAFETY: both blocks hold at least that many bytes, and fresh is a new block.
      AU_UNSAFE compiler::memcpy(fresh, ptr, old_size < new_size ? old_size : new_size);
      return fresh;
    }

    inline auto free(void *ptr, usize size, usize align) const -> void
    {
      AU_UNUSED(ptr);
      AU_UNUSED(size);
      AU_UNUSED(align);
    }

    inline auto clear() -> void
    {
#if !defined(NDEBUG)
      if (debug_live_handles() != 0)
        panic_at("ArenaAllocator::clear: AllocatorRef handles are still alive", __FILE__, __LINE__);
#endif
      set_used(0);
    }

    // How much of the buffer is taken, padding included.
    [[nodiscard]] auto used() const noexcept -> usize
    {
      // SAFETY: a copy, and the arena stays on one thread.
      AU_UNSAFE return m_offset;
    }

    [[nodiscard]] friend auto operator==(const ArenaAllocator &a, const ArenaAllocator &b) noexcept -> bool
    {
      return a.m_buffer.data() == b.m_buffer.data();
    }

private:
    auto set_used(usize offset) const noexcept -> void
    {
      // SAFETY: nobody borrows the offset, and the arena stays on one thread.
      AU_UNSAFE m_offset = offset;
    }

    std::span<u8> AU_IN(memory) m_buffer;
    // SAFETY: the handles change it through a shared arena, always on the same thread. Never above the size.
    AU_UNSAFE mutable usize m_offset = 0;
#if !defined(NDEBUG)
    detail::HandleCount m_handles;
#endif
  };

  static_assert(AllocatorType<ArenaAllocator>, "Allocator class must conform to AllocatorT");
} // namespace au::memory

export namespace au::memory
{
  // Non-owning, copyable handle to a stateful allocator. Every copy points at
  // the same allocator, so containers that copy their allocator (Vec through
  // StdAllocatorAdapter, BasicString, Box, Arc) all draw from one shared state.
  // Two handles compare equal when they point at the same allocator. The
  // referenced allocator must outlive every handle and every allocation made
  // through it. There is no default (null) handle. In debug builds the handle
  // registers its address with allocators that track handles (ArenaAllocator),
  // so it must not be relocated bytewise; in release builds it is a trivially
  // copyable pointer.
  template<AllocatorType A> class AU_LIFETIME(shared) AllocatorRef final : public AllocatorBase
  {
public:
    using allocator_type = A;

    // SAFETY: passes everything on to an allocator that keeps the promise.
    AU_UNSAFE constexpr explicit AllocatorRef(const A &AU_IN(shared) alloc) noexcept
        : m_alloc(&alloc)
#if !defined(NDEBUG)
          ,
          m_ticket(count_of(alloc))
#endif
    {
    }

    [[nodiscard]] inline auto alloc(usize size) const -> void *
    {
      // SAFETY: m_alloc is never null, and the allocator outlives every handle (see above).
      AU_UNSAFE return m_alloc->alloc(size);
    }

    [[nodiscard]] inline auto alloc(usize size, usize align) const -> void *
    {
      // SAFETY: m_alloc is never null, and the allocator outlives every handle (see above).
      AU_UNSAFE return m_alloc->alloc(size, align);
    }

    [[nodiscard]] inline auto try_alloc(usize size) const -> void *
      requires requires(const A &a, usize s) {
        { a.try_alloc(s) } -> std::same_as<void *>;
      }
    {
      // SAFETY: m_alloc is never null, and the allocator outlives every handle (see above).
      AU_UNSAFE return m_alloc->try_alloc(size);
    }

    [[nodiscard]] inline auto try_alloc(usize size, usize align) const -> void *
      requires requires(const A &a, usize s) {
        { a.try_alloc(s, s) } -> std::same_as<void *>;
      }
    {
      // SAFETY: m_alloc is never null, and the allocator outlives every handle (see above).
      AU_UNSAFE return m_alloc->try_alloc(size, align);
    }

    AU_NEEDS_TRUSTED("ptr is null, or a block of old_size bytes from this allocator")

    [[nodiscard]] inline auto realloc(void *ptr, usize old_size, usize new_size, usize align) const -> void *
    {
      // SAFETY: m_alloc is never null, and the allocator outlives every handle (see above).
      AU_UNSAFE return m_alloc->realloc(ptr, old_size, new_size, align);
    }

    AU_NEEDS_TRUSTED("ptr is null, or a block from this allocator that nobody uses again")

    inline auto free(void *ptr, usize size, usize align) const -> void
    {
      // SAFETY: m_alloc is never null, and the allocator outlives every handle (see above).
      AU_UNSAFE m_alloc->free(ptr, size, align);
    }

    [[nodiscard]] constexpr auto get() const noexcept -> const A &AU_IN(shared)
    {
      // SAFETY: m_alloc is never null, and the allocator outlives every handle (see above).
      AU_UNSAFE return *m_alloc;
    }

    [[nodiscard]] friend constexpr auto operator==(const AllocatorRef &a, const AllocatorRef &b) noexcept -> bool
    {
      return a.m_alloc == b.m_alloc;
    }

private:
#if !defined(NDEBUG)
    [[nodiscard]] static constexpr auto count_of(const A &AU_IN(a) alloc) noexcept
        -> const detail::HandleCount *AU_IN(a)
    {
      if constexpr (requires { alloc.debug_handles(); })
        return &alloc.debug_handles();
      else
        return nullptr;
    }
#endif

    // SAFETY: set by the constructor, to an allocator that outlives the handle.
    AU_UNSAFE const A *AU_IN(shared) m_alloc;
#if !defined(NDEBUG)
    detail::HandleTicket AU_IN(shared) m_ticket;
#endif
  };

  static_assert(AllocatorHandle<AllocatorRef<ArenaAllocator>>, "AllocatorRef must be a copyable allocator");
  static_assert(!AllocatorHandle<ArenaAllocator>, "ArenaAllocator must only be shared through AllocatorRef");
#if defined(NDEBUG)
  static_assert(std::is_trivially_copyable_v<AllocatorRef<ArenaAllocator>> &&
                    sizeof(AllocatorRef<ArenaAllocator>) == sizeof(ArenaAllocator *),
                "AllocatorRef must be a plain pointer in release builds");
#endif
} // namespace au::memory

export namespace au::memory
{
  template<typename T, typename Allocator = HeapAllocator>
  struct AU_SEND("only has its allocator", send) AU_SYNC("a shared unique_ptr never calls it", sync) AuxidDeleter
  {
    constexpr AuxidDeleter() noexcept
      requires std::default_initializable<Allocator>
    = default;

    constexpr explicit AuxidDeleter(Allocator alloc) noexcept : m_alloc(std::move(alloc))
    {
    }

    AU_NEEDS_TRUSTED("ptr is null, or a live object from the same allocator that nobody uses again")

    constexpr auto operator()(T *ptr) const noexcept -> void
    {
      if (ptr)
      {
        // SAFETY: unique_ptr passes the object it owns, once. The allocator is a handle: free changes
        // nothing in it, so dropping const is harmless.
        AU_UNSAFE
        {
          ptr->~T();
          const_cast<AuxidDeleter *>(this)->m_alloc.free(ptr, sizeof(T), alignof(T));
        }
      }
    }

    [[nodiscard]] constexpr auto allocator() const noexcept -> const Allocator &
    {
      return m_alloc;
    }

private:
    AUXID_NO_UNIQUE_ADDRESS Allocator m_alloc{};
  };

  // What a DynBox calls. It remembers which class the object really has, so that class needs no virtual destructor.
  template<typename T, typename Allocator = HeapAllocator>
  struct AU_SEND("only has its allocator", send) AU_SYNC("a shared unique_ptr never calls it", sync) DynDeleter
  {
    constexpr DynDeleter() noexcept
      requires std::default_initializable<Allocator>
    = default;

    template<typename Derived>
      requires std::derived_from<Derived, T>
    AU_TRUSTED("drop<Derived> destroys and frees what the other deleter would")
    AU_IMPLICIT constexpr DynDeleter(const AuxidDeleter<Derived, Allocator> &other) noexcept
        : m_alloc(other.allocator()), m_drop(&drop<Derived>)
    {
    }

    AU_NEEDS_TRUSTED("ptr is null, or the object of the Box that this was made from, and nobody uses it again")

    constexpr auto operator()(T *ptr) const noexcept -> void
    {
      if (!ptr)
        return;
      if (!m_drop)
        panic_at("DynBox: has an object that did not come from a Box", __FILE__, __LINE__);
      // SAFETY: a unique_ptr moves its pointer and its deleter together, so drop belongs to this object.
      AU_UNSAFE m_drop(ptr, m_alloc);
    }

private:
    template<typename Derived>
    AU_NEEDS_TRUSTED("ptr is a live Derived from this allocator, and nobody uses it again")
    static auto drop(T *ptr, const Allocator &alloc) noexcept -> void
    {
      // SAFETY: the caller promises that this is a Derived, and a live one that a Box owned.
      AU_UNSAFE AuxidDeleter<Derived, Allocator>{alloc}(static_cast<Derived *>(ptr));
    }

    AUXID_NO_UNIQUE_ADDRESS Allocator m_alloc{};
    void (*m_drop)(T *, const Allocator &) noexcept = nullptr;
  };

  template<typename T, typename Allocator> using BoxAllocatorDeleter = AuxidDeleter<T, Allocator>;

  template<typename T, typename Deleter = AuxidDeleter<T, HeapAllocator>> using Box = std::unique_ptr<T, Deleter>;

  // Owns an object of T or of a class derived from it. A Box of such a class turns into one:
  //   Vec<DynBox<Shape>> shapes;
  //   shapes.push_back(make_box<Circle>(2.0f));
  template<typename T, typename Allocator = HeapAllocator> using DynBox = std::unique_ptr<T, DynDeleter<T, Allocator>>;

  template<typename T, AllocatorHandle Allocator = HeapAllocator, typename... Args>
  [[nodiscard]] auto make_box(Allocator alloc, Args &&...args) -> Box<T, AuxidDeleter<T, Allocator>>
  {
    AU_ENSURES(box, box != nullptr);
    void *mem = alloc.alloc(sizeof(T), alignof(T));
    if (!mem)
      panic_at("make_box: allocation failed", __FILE__, __LINE__);
    // SAFETY: mem is fresh, not null, and has the size and alignment of T.
    AU_UNSAFE T *ptr = new (mem) T(std::forward<Args>(args)...);
    // SAFETY: the box is the only owner, and its deleter frees through the same allocator.
    AU_UNSAFE return Box<T, AuxidDeleter<T, Allocator>>(ptr, AuxidDeleter<T, Allocator>(alloc));
  }

  template<typename T, typename... Args>
    requires NoLeadingUnsharedAllocator<Args...>
  [[nodiscard]] auto make_box(Args &&...args) -> Box<T, AuxidDeleter<T, HeapAllocator>>
  {
    return make_box<T, HeapAllocator>(HeapAllocator{}, std::forward<Args>(args)...);
  }

  // For code that goes on without memory, such as a kernel: the box is null if there was none, and then nothing was
  // moved out of the arguments. Compare it with null before use.
  template<typename T, AllocatorHandle Allocator = HeapAllocator, typename... Args>
  [[nodiscard]] auto try_make_box(Allocator alloc, Args &&...args) -> Box<T, AuxidDeleter<T, Allocator>>
  {
    void *mem = alloc.try_alloc(sizeof(T), alignof(T));
    T *ptr = nullptr;
    // SAFETY: mem is fresh, not null, and has the size and alignment of T.
    AU_UNSAFE if (mem) ptr = new (mem) T(std::forward<Args>(args)...);
    // SAFETY: null, or the box is the only owner, and its deleter frees through the same allocator.
    AU_UNSAFE return Box<T, AuxidDeleter<T, Allocator>>(ptr, AuxidDeleter<T, Allocator>(alloc));
  }

  template<typename T, typename... Args>
    requires NoLeadingUnsharedAllocator<Args...>
  [[nodiscard]] auto try_make_box(Args &&...args) -> Box<T, AuxidDeleter<T, HeapAllocator>>
  {
    return try_make_box<T, HeapAllocator>(HeapAllocator{}, std::forward<Args>(args)...);
  }

  template<typename T, AllocatorHandle Allocator = HeapAllocator, typename... Args>
  [[nodiscard]] auto make_box_protected(Allocator alloc, Args &&...args) -> Box<T, AuxidDeleter<T, Allocator>>
  {
    AU_ENSURES(box, box != nullptr);

    struct Enabler : public T
    {
      explicit Enabler(Args &&...a) : T(std::forward<Args>(a)...)
      {
      }
    };

    void *mem = alloc.alloc(sizeof(T), alignof(T));
    if (!mem)
      panic_at("make_box_protected: allocation failed", __FILE__, __LINE__);
    // SAFETY: mem is fresh, not null, and has the size and alignment of T. Enabler adds no members.
    AU_UNSAFE T *ptr = new (mem) Enabler(std::forward<Args>(args)...);
    // SAFETY: the box is the only owner, and its deleter frees through the same allocator.
    AU_UNSAFE return Box<T, AuxidDeleter<T, Allocator>>(ptr, AuxidDeleter<T, Allocator>(alloc));
  }

  template<typename T, typename... Args>
    requires NoLeadingUnsharedAllocator<Args...>
  [[nodiscard]] auto make_box_protected(Args &&...args) -> Box<T, AuxidDeleter<T, HeapAllocator>>
  {
    return make_box_protected<T, HeapAllocator>(HeapAllocator{}, std::forward<Args>(args)...);
  }
} // namespace au::memory

export namespace au
{
  namespace detail
  {
    template<typename R, typename F, typename... Args>
    concept CallableAs = requires(F &f, Args &&...args) {
      requires std::is_void_v<R> || std::same_as<R, decltype(f(static_cast<Args &&>(args)...))>;
      f(static_cast<Args &&>(args)...);
    };
  } // namespace detail

  template<typename Signature> class Function;

  // Owns something to call, such as a lambda with what it captured. It can be moved, but not copied, and is only empty
  // after a move. What it calls returns exactly R, or anything if R is void.
  //
  //   HashMap<String, Function<auto(StringView)->bool>> commands;
  //   commands.insert_or_assign(String("quit"), [](StringView) -> bool { return false; });
  //
  // Captures cannot borrow from a variable that ends, because the type does not say so. Take a template parameter
  // instead where a function is only called and not kept.
  template<typename R, typename... Args> class Function<auto(Args...)->R>
  {
public:
    template<typename F>
      requires(!std::same_as<F, Function> && std::move_constructible<F> && detail::CallableAs<R, F, Args...>)
    AU_IMPLICIT Function(AU_CALLED_LATER F AU_IN(static) f)
        : m_object(memory::HeapAllocator{}.alloc(sizeof(F), alignof(F))), m_table(&TABLE<F>)
    {
      if constexpr (std::is_pointer_v<F>)
        if (f == nullptr)
          panic_at("Function: made from a null pointer", __FILE__, __LINE__);
      // SAFETY: alloc() ends the program if there is no memory, and the block has the size and alignment of F.
      AU_UNSAFE new (m_object) F(std::move(f));
    }

    Function(const Function &) = delete;
    auto operator=(const Function &) -> Function & = delete;

    // SAFETY: only one Function has the object afterwards.
    AU_UNSAFE Function(Function &&other) noexcept
        : m_object(std::exchange(other.m_object, nullptr)), m_table(other.m_table)
    {
    }

    auto operator=(Function &&other) noexcept -> Function &
    {
      if (this != &other)
      {
        // The old one goes last, because `other` may be inside it.
        Function old(std::move(*this));
        // SAFETY: old has the old object now, and only this one gets the new one.
        AU_UNSAFE void *object = std::exchange(other.m_object, nullptr);
        m_object = object;
        m_table = other.m_table;
      }
      return *this;
    }

    ~Function()
    {
      // SAFETY: the constructor made the object together with its table, and only this Function has it.
      AU_UNSAFE if (m_object) m_table->drop(m_object);
    }

    auto operator()(Args... args) -> R
    {
      if (!m_object)
        panic_at("Function: called after it was moved from", __FILE__, __LINE__);
      // SAFETY: the table belongs to the object. The constructor checked that the types say everything about the call.
      AU_UNSAFE return m_table->call(m_object, static_cast<Args &&>(args)...);
    }

private:
    struct Table
    {
      R (*call)(void *, Args &&...);
      void (*drop)(void *) noexcept;
    };

    template<typename F>
    AU_NEEDS_TRUSTED("object is a live F")
    // SAFETY: the caller promises that this is a live F.
    AU_UNSAFE static auto call_object(void *object, Args &&...args) -> R
    {
      if constexpr (std::is_void_v<R>)
        static_cast<void>((*static_cast<F *>(object))(static_cast<Args &&>(args)...));
      else
        return (*static_cast<F *>(object))(static_cast<Args &&>(args)...);
    }

    template<typename F>
    AU_NEEDS_TRUSTED("object is a live F from the heap, and nobody uses it again")
    static auto drop_object(void *object) noexcept -> void
    {
      // SAFETY: the caller promises that this is a live F, and the constructor allocated it with this size.
      AU_UNSAFE
      {
        static_cast<F *>(object)->~F();
        memory::HeapAllocator{}.free(object, sizeof(F), alignof(F));
      }
    }

    // SAFETY: only used together with an object of the same F.
    template<typename F> AU_UNSAFE static constexpr Table TABLE{&call_object<F>, &drop_object<F>};

    // SAFETY: the object that the constructor made, or null after a move.
    AU_UNSAFE void *m_object;
    const Table *AU_IN(static) m_table;
  };

  template<typename Signature> class SendFunction;

  // A Function that may go to another thread, so everything in it has to be able to.
  template<typename R, typename... Args>
  class AU_SEND("the constructor only takes what may go to another thread") SendFunction<auto(Args...)->R>
  {
public:
    template<typename F>
      requires(!std::same_as<F, SendFunction> && std::move_constructible<F> && detail::CallableAs<R, F, Args...>)
    AU_IMPLICIT SendFunction(AU_CALLED_LATER AU_NEEDS_SEND F AU_IN(static) f) : m_function(std::move(f))
    {
    }

    auto operator()(Args... args) -> R
    {
      return m_function(static_cast<Args &&>(args)...);
    }

private:
    Function<auto(Args...)->R> m_function;
  };
} // namespace au

export namespace au::memory
{
  // Far below where the count would start again at zero, so that threads that pass it at the same time still stop.
  inline constexpr u32 MAX_OWNERS = static_cast<u32>(-1) / 2;

  // Shares one value between owners, also on several threads. The value is const while it is shared, because
  // another owner could read it at the same time. To change it, put it in a Mutex: Arc<Mutex<T>>.
  template<typename T, AllocatorHandle Allocator = HeapAllocator>
  class AU_SEND("the count is atomic, and the value is const while it is shared")
      AU_SYNC("the count is atomic, and the value is const while it is shared") Arc
  {
public:
    struct ControlBlock
    {
      std::atomic<u32> refs;
      T storage;

      template<typename... Args> explicit ControlBlock(Args &&...args) : refs(1), storage(std::forward<Args>(args)...)
      {
      }
    };

    constexpr Arc() noexcept
      requires std::default_initializable<Allocator>
    = default;

    ~Arc()
    {
      release();
    }

    // SAFETY: handles to one allocator may be copied, and free nothing themselves.
    AU_UNSAFE Arc(const Arc &other) noexcept : m_block(other.m_block), m_alloc(other.m_alloc)
    {
      retain();
    }

    Arc(Arc &&other) noexcept : m_block(other.m_block), m_alloc(other.m_alloc)
    {
      other.m_block = nullptr;
    }

    auto operator=(const Arc &other) noexcept -> Arc &
    {
      if (this != &other)
        replace(Arc(other));
      return *this;
    }

    auto operator=(Arc &&other) noexcept -> Arc &
    {
      if (this != &other)
        replace(Arc(std::move(other)));
      return *this;
    }

    [[nodiscard]] auto get() const noexcept -> const T *
    {
      // SAFETY: m_block is null or a block this Arc holds a reference to.
      AU_UNSAFE return m_block ? &m_block->storage : nullptr;
    }

    [[nodiscard]] auto operator->() const noexcept -> const T *
    {
      if (!m_block)
        panic_at("Arc: used while empty", __FILE__, __LINE__);
      // SAFETY: checked, and this Arc holds a reference.
      AU_UNSAFE return &m_block->storage;
    }

    [[nodiscard]] auto operator*() const noexcept -> const T &
    {
      if (!m_block)
        panic_at("Arc: used while empty", __FILE__, __LINE__);
      // SAFETY: checked, and this Arc holds a reference.
      AU_UNSAFE return m_block->storage;
    }

    // True if this is the only owner, so get_mut can be called.
    [[nodiscard]] auto is_unique() const noexcept -> bool
    {
      // SAFETY: m_block is null or a block this Arc holds a reference to. Acquire, to see what the last other
      // owner did before it let go.
      AU_UNSAFE return m_block && m_block->refs.load(std::memory_order_acquire) == 1;
    }

    // The value, to change it. Stops the program if there is another owner.
    [[nodiscard]] auto get_mut() noexcept -> T &
    {
      if (!is_unique())
        panic_at("Arc::get_mut: empty, or shared with another owner", __FILE__, __LINE__);
      // SAFETY: nobody else has a reference, and only this Arc could give out a new one.
      AU_UNSAFE return m_block->storage;
    }

    [[nodiscard]] explicit operator bool() const noexcept
    {
      return m_block != nullptr;
    }

    [[nodiscard]] auto use_count() const noexcept -> u32
    {
      // SAFETY: m_block is null or a block this Arc holds a reference to.
      AU_UNSAFE return m_block ? m_block->refs.load(std::memory_order_relaxed) : 0;
    }

    auto reset() noexcept -> void
    {
      release();
      m_block = nullptr;
    }

    [[nodiscard]] auto operator==(const Arc &rhs) const noexcept -> bool
    {
      return m_block == rhs.m_block;
    }

    [[nodiscard]] auto operator==(decltype(nullptr)) const noexcept -> bool
    {
      return m_block == nullptr;
    }

    AU_NEEDS_TRUSTED("cb is null, or a block from alloc with a reference that becomes this Arc's")

    // SAFETY: handles to one allocator may be copied, and free nothing themselves.
    AU_UNSAFE constexpr Arc(ControlBlock *cb, Allocator alloc) noexcept : m_block(cb), m_alloc(alloc)
    {
    }

private:
    // `incoming` is a separate object and the old block is released last: the
    // assignment source may live inside that block (node = node->next).
    auto replace(Arc &&incoming) noexcept -> void
    {
      const Arc outgoing(std::move(*this));
      m_block = incoming.m_block;
      m_alloc = incoming.m_alloc;
      incoming.m_block = nullptr;
    }

    auto retain() const noexcept -> void
    {
      // SAFETY: m_block is null or a block this Arc, or the one it was copied from, holds a reference to.
      AU_UNSAFE if (m_block && m_block->refs.fetch_add(1, std::memory_order_relaxed) > MAX_OWNERS)
          panic_at("Arc: too many owners", __FILE__, __LINE__);
    }

    auto release() noexcept -> void
    {
      if (!m_block)
        return;
      // SAFETY: this Arc holds a reference, so the block is alive; taking the last one leaves it to this thread.
      AU_UNSAFE if (m_block->refs.fetch_sub(1, std::memory_order_release) == 1)
      {
        std::atomic_thread_fence(std::memory_order_acquire);
        m_block->~ControlBlock();
        m_alloc.free(m_block, sizeof(ControlBlock), alignof(ControlBlock));
      }
    }

    // SAFETY: shared by all copies of this Arc, and the last one frees it.
    AU_UNSAFE ControlBlock *m_block = nullptr;
    AUXID_NO_UNIQUE_ADDRESS Allocator m_alloc{};
  };

  template<typename T, AllocatorHandle Allocator = HeapAllocator, typename... Args>
  [[nodiscard]] auto make_arc(Allocator alloc, Args &&...args) -> Arc<T, Allocator>
  {
    using CB = typename Arc<T, Allocator>::ControlBlock;
    void *mem = alloc.alloc(sizeof(CB), alignof(CB));
    if (!mem)
      panic_at("make_arc: allocation failed", __FILE__, __LINE__);
    // SAFETY: mem is fresh, not null, and has the size and alignment of CB.
    AU_UNSAFE auto *cb = new (mem) CB(std::forward<Args>(args)...);
    // SAFETY: the new block, with its first reference.
    AU_UNSAFE return Arc<T, Allocator>(cb, alloc);
  }

  template<typename T, typename... Args>
    requires NoLeadingUnsharedAllocator<Args...>
  [[nodiscard]] auto make_arc(Args &&...args) -> Arc<T, HeapAllocator>
  {
    return make_arc<T, HeapAllocator>(HeapAllocator{}, std::forward<Args>(args)...);
  }

  // Known limitation: unlike make_box_protected (which placement-constructs the
  // Enabler directly), this constructs T's ControlBlock storage FROM an Enabler
  // temporary — so T additionally needs an accessible copy/move constructor.
  template<typename T, AllocatorHandle Allocator = HeapAllocator, typename... Args>
  [[nodiscard]] auto make_arc_protected(Allocator alloc, Args &&...args) -> Arc<T, Allocator>
  {
    struct Enabler : public T
    {
      explicit Enabler(Args &&...a) : T(std::forward<Args>(a)...)
      {
      }
    };

    using CB = typename Arc<T, Allocator>::ControlBlock;
    void *mem = alloc.alloc(sizeof(CB), alignof(CB));
    if (!mem)
      panic_at("make_arc_protected: allocation failed", __FILE__, __LINE__);
    // SAFETY: mem is fresh, not null, and has the size and alignment of CB.
    AU_UNSAFE auto *cb = new (mem) CB(Enabler(std::forward<Args>(args)...));
    // SAFETY: the new block, with its first reference.
    AU_UNSAFE return Arc<T, Allocator>(cb, alloc);
  }

  template<typename T, typename... Args>
    requires NoLeadingUnsharedAllocator<Args...>
  [[nodiscard]] auto make_arc_protected(Args &&...args) -> Arc<T, HeapAllocator>
  {
    return make_arc_protected<T, HeapAllocator>(HeapAllocator{}, std::forward<Args>(args)...);
  }

  class AU_SEND("the count is atomic") AU_SYNC("the count is atomic") RefCounted
  {
public:
    constexpr RefCounted() noexcept = default;

    RefCounted(const RefCounted &) noexcept : m_refs(0)
    {
    }

    auto operator=(const RefCounted &) noexcept -> RefCounted &
    {
      return *this;
    }

    AU_NEEDS_TRUSTED("arc_release() is called once for it")

    auto arc_retain() const noexcept -> void
    {
      // SAFETY: the count is atomic.
      AU_UNSAFE if (m_refs.fetch_add(1, std::memory_order_relaxed) > MAX_OWNERS)
          panic_at("IntrusiveArc: too many owners", __FILE__, __LINE__);
    }

    AU_NEEDS_TRUSTED("the caller gives up a reference that it has, and frees the object if this is true")

    [[nodiscard]] auto arc_release() const noexcept -> bool
    {
      // SAFETY: the count is atomic.
      AU_UNSAFE if (m_refs.fetch_sub(1, std::memory_order_release) == 1)
      {
        std::atomic_thread_fence(std::memory_order_acquire);
        return true;
      }
      return false;
    }

    // Acquire, to see what the last other owner did before it let go.
    [[nodiscard]] auto arc_is_unique() const noexcept -> bool
    {
      // SAFETY: the count is atomic.
      AU_UNSAFE return m_refs.load(std::memory_order_acquire) == 1;
    }

    [[nodiscard]] auto arc_count() const noexcept -> u32
    {
      // SAFETY: the count is atomic.
      AU_UNSAFE return m_refs.load(std::memory_order_relaxed);
    }

private:
    // SAFETY: made to be changed by threads that share it.
    AU_UNSAFE mutable std::atomic<u32> m_refs{0};
  };

  // An Arc whose value counts its own owners. Its value is const while it is shared, too.
  template<typename T, AllocatorHandle Allocator = HeapAllocator>
  class AU_SEND("the count is atomic, and the value is const while it is shared")
      AU_SYNC("the count is atomic, and the value is const while it is shared") IntrusiveArc
  {
    static_assert(std::is_base_of_v<RefCounted, T>, "IntrusiveArc<T> requires T : RefCounted");

public:
    constexpr IntrusiveArc() noexcept
      requires std::default_initializable<Allocator>
    = default;

    AU_NEEDS_TRUSTED("ptr is null, or a live object from the same allocator")

    // SAFETY: the caller promises it.
    AU_UNSAFE explicit IntrusiveArc(T *ptr) noexcept
      requires std::default_initializable<Allocator>
        : IntrusiveArc(ptr, Allocator{})
    {
    }

    AU_NEEDS_TRUSTED("ptr is null, or a live object from alloc")

    explicit IntrusiveArc(T *ptr, Allocator alloc) noexcept : m_ptr(ptr), m_alloc(alloc)
    {
      // SAFETY: checked, and the caller keeps the object alive until this reference is taken.
      AU_UNSAFE if (m_ptr) m_ptr->arc_retain();
    }

    ~IntrusiveArc()
    {
      release();
    }

    IntrusiveArc(const IntrusiveArc &o) noexcept : m_ptr(o.m_ptr), m_alloc(o.m_alloc)
    {
      // SAFETY: checked, and the caller keeps the object alive until this reference is taken.
      AU_UNSAFE if (m_ptr) m_ptr->arc_retain();
    }

    IntrusiveArc(IntrusiveArc &&o) noexcept : m_ptr(o.m_ptr), m_alloc(o.m_alloc)
    {
      o.m_ptr = nullptr;
    }

    auto operator=(const IntrusiveArc &o) noexcept -> IntrusiveArc &
    {
      if (this != &o)
        replace(IntrusiveArc(o));
      return *this;
    }

    auto operator=(IntrusiveArc &&o) noexcept -> IntrusiveArc &
    {
      if (this != &o)
        replace(IntrusiveArc(std::move(o)));
      return *this;
    }

    [[nodiscard]] auto get() const noexcept -> const T *
    {
      return m_ptr;
    }

    [[nodiscard]] auto operator->() const noexcept -> const T *
    {
      if (!m_ptr)
        panic_at("IntrusiveArc: used while empty", __FILE__, __LINE__);
      // SAFETY: checked, and this IntrusiveArc holds a reference.
      AU_UNSAFE return m_ptr;
    }

    [[nodiscard]] auto operator*() const noexcept -> const T &
    {
      if (!m_ptr)
        panic_at("IntrusiveArc: used while empty", __FILE__, __LINE__);
      // SAFETY: checked, and this IntrusiveArc holds a reference.
      AU_UNSAFE return *m_ptr;
    }

    // True if this is the only owner, so get_mut can be called.
    [[nodiscard]] auto is_unique() const noexcept -> bool
    {
      // SAFETY: m_ptr is null or an object this IntrusiveArc holds a reference to.
      AU_UNSAFE return m_ptr && m_ptr->arc_is_unique();
    }

    // The value, to change it. Stops the program if there is another owner.
    [[nodiscard]] auto get_mut() noexcept -> T &
    {
      if (!is_unique())
        panic_at("IntrusiveArc::get_mut: empty, or shared with another owner", __FILE__, __LINE__);
      // SAFETY: nobody else has a reference, and only this IntrusiveArc could give out a new one.
      AU_UNSAFE return *m_ptr;
    }

    [[nodiscard]] explicit operator bool() const noexcept
    {
      return m_ptr != nullptr;
    }

    [[nodiscard]] auto use_count() const noexcept -> u32
    {
      // SAFETY: m_ptr is null or an object this IntrusiveArc holds a reference to.
      AU_UNSAFE return m_ptr ? m_ptr->arc_count() : 0;
    }

    auto reset() noexcept -> void
    {
      release();
      m_ptr = nullptr;
    }

    [[nodiscard]] auto operator==(const IntrusiveArc &rhs) const noexcept -> bool
    {
      return m_ptr == rhs.m_ptr;
    }

    [[nodiscard]] auto operator==(decltype(nullptr)) const noexcept -> bool
    {
      return m_ptr == nullptr;
    }

private:
    // Same ordering as Arc::replace.
    auto replace(IntrusiveArc &&incoming) noexcept -> void
    {
      const IntrusiveArc outgoing(std::move(*this));
      m_ptr = incoming.m_ptr;
      m_alloc = incoming.m_alloc;
      incoming.m_ptr = nullptr;
    }

    auto release() noexcept -> void
    {
      // SAFETY: this IntrusiveArc holds a reference, so the object is alive; taking the last one leaves it to
      // this thread. It came from m_alloc, which the constructor requires.
      AU_UNSAFE if (m_ptr && m_ptr->arc_release())
      {
        m_ptr->~T();
        m_alloc.free(m_ptr, sizeof(T), alignof(T));
      }
    }

    // SAFETY: shared by all copies of this IntrusiveArc, and the last one frees it.
    AU_UNSAFE T *m_ptr = nullptr;
    AUXID_NO_UNIQUE_ADDRESS Allocator m_alloc{};
  };

  template<typename T, AllocatorHandle Allocator = HeapAllocator, typename... Args>
  [[nodiscard]] auto make_intrusive_arc(Allocator alloc, Args &&...args) -> IntrusiveArc<T, Allocator>
  {
    void *mem = alloc.alloc(sizeof(T), alignof(T));
    if (!mem)
      panic_at("make_intrusive_arc: allocation failed", __FILE__, __LINE__);
    // SAFETY: mem is fresh, not null, and has the size and alignment of T.
    AU_UNSAFE auto *p = new (mem) T(std::forward<Args>(args)...);
    // SAFETY: p is a new object from alloc.
    AU_UNSAFE return IntrusiveArc<T, Allocator>(p, alloc);
  }

  template<typename T, typename... Args>
    requires NoLeadingUnsharedAllocator<Args...>
  [[nodiscard]] auto make_intrusive_arc(Args &&...args) -> IntrusiveArc<T, HeapAllocator>
  {
    return make_intrusive_arc<T, HeapAllocator>(HeapAllocator{}, std::forward<Args>(args)...);
  }
} // namespace au::memory

// Memory operations on secrets (keys, MACs, passwords) that the optimizer must not shortcut.
export namespace au::memory
{
  // Whether two n-byte blocks hold the same bytes, taking the same time wherever they differ,
  // so the comparison does not leak how much of a secret matched.
  // SAFETY: the caller passes n readable bytes on both sides; volatile keeps every read.
  AU_UNSAFE AU_NEEDS_TRUSTED("both have n readable bytes")
      [[nodiscard]] inline auto constant_time_equal(const void *a, const void *b, usize n) noexcept -> bool
  {
    const auto *x = static_cast<const volatile u8 *>(a);
    const auto *y = static_cast<const volatile u8 *>(b);
    // Every byte is read and folded in; nothing branches on the data.
    u8 diff = 0;
    for (usize i = 0; i < n; ++i)
    {
      diff = static_cast<u8>(diff | (x[i] ^ y[i]));
    }
    return diff == 0;
  }

  // Fills n bytes with zero even when nothing reads them again, where a plain memset may be
  // removed as a dead store. Use it to wipe a secret before its memory is released.
  // SAFETY: the caller passes n writable bytes; volatile stores cannot be dropped.
  AU_UNSAFE AU_NEEDS_TRUSTED("dst has n writable bytes") inline auto secure_zero(void *dst, usize n) noexcept -> void
  {
    auto *p = static_cast<volatile u8 *>(dst);
    for (usize i = 0; i < n; ++i)
    {
      p[i] = 0;
    }
  }
} // namespace au::memory

export namespace au
{
  using ::au::memory::Arc;
  using ::au::memory::IntrusiveArc;
  using ::au::memory::make_arc;
  using ::au::memory::make_arc_protected;
  using ::au::memory::make_intrusive_arc;
  using ::au::memory::RefCounted;

  using ::au::memory::AuxidDeleter;
  using ::au::memory::Box;
  using ::au::memory::BoxAllocatorDeleter;
  using ::au::memory::DynBox;
  using ::au::memory::DynDeleter;
  using ::au::memory::make_box;
  using ::au::memory::make_box_protected;
  using ::au::memory::try_make_box;
} // namespace au
