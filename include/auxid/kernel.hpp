// Auxid: The Rigid C++ Platform.
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// SPDX-License-Identifier: Apache-2.0 OR MIT
// This source code is licensed under the Apache License, Version 2.0, or the MIT License, at your option.
// Copies of both licenses are in the LICENSE-APACHE and LICENSE-MIT files at the root of this project.

// Small types for kernels and drivers, so that Strict code can use locks, device registers and pointers from user
// mode without trusted code of its own. A plain header, for code with and without `import auxid;`.
//
//   Locked<T, Lock>              A value behind the kernel's own lock. The lock is the only way to it.
//   DeviceMemory, DeviceRegister The registers of a device
//   UserPointer<T, Space>        An address from user mode. It can only be copied from and to, and never followed.
//   PhysicalAddress, VirtualAddress  Two types, so that nobody mixes them up
//   AU_LAYOUT(type, size, (member, offset), …)  Stops the build if a struct has another layout
//
// None of this knows about interrupt levels, the order of locks, or what a device does.

#pragma once

#include <auxid/validator.hpp>

#include <compare>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <type_traits>
#include <utility>

namespace au::kernel
{
  // ---- Locks

  // What the lock of a kernel derives from. Its constructor is the promise, so it belongs into trusted code:
  //
  //   class SpinLock final : public au::kernel::ExclusiveLock
  //   {
  //   public:
  //     AU_TRUSTED("only one CPU gets out of acquire() until release()") constexpr SpinLock() {}
  //     auto acquire() const -> Irql;             // What release() needs, or void
  //     auto release(Irql before) const -> void;
  //     …
  //   };
  //
  // Taking a lock twice on one CPU has to stop the system in acquire(). Neither the validator nor Locked notices it.
  class ExclusiveLock
  {
public:
    ExclusiveLock(const ExclusiveLock &) = delete;
    auto operator=(const ExclusiveLock &) -> ExclusiveLock & = delete;

protected:
    AU_NEEDS_TRUSTED(
        "after acquire(), nobody else gets out of it before release(), and each sees what the last one wrote")

    constexpr ExclusiveLock()
    {
    }

    ~ExclusiveLock() = default;
  };

  // `final`, because a class that derives from a right lock could hide its functions behind wrong ones.
  template<typename L>
  concept LockPolicy = std::derived_from<L, ExclusiveLock> && std::is_final_v<L> && requires(const L &lock) {
    lock.acquire();
    requires requires { lock.release(); } || requires { lock.release(lock.acquire()); };
  };

  template<typename T, LockPolicy L> class Locked;

  // The value of a Locked that is held. Lets go of the lock at the end of its scope.
  template<typename T, LockPolicy L> class [[nodiscard]] AU_LIFETIME(lock) LockGuard
  {
    struct Nothing
    {
    };

    static constexpr bool HAS_STATE = !std::is_void_v<decltype(std::declval<const L &>().acquire())>;
    using State = std::conditional_t<HAS_STATE, decltype(std::declval<const L &>().acquire()), Nothing>;
    static_assert(!HAS_STATE || (std::is_trivially_copyable_v<State> && !std::is_reference_v<State>),
                  "acquire() gives a small value, such as the interrupt level from before");

public:
    LockGuard(const LockGuard &) = delete;
    auto operator=(const LockGuard &) -> LockGuard & = delete;

    ~LockGuard()
    {
      AU_TRUSTED("taken by the constructor, and what is locked outlives its guard")
      {
        if constexpr (HAS_STATE)
          m_locked.m_lock.release(m_state);
        else
          m_locked.m_lock.release();
      }
    }

    [[nodiscard]] auto operator*() -> T &
    {
      AU_TRUSTED("nobody else reaches the value while this guard exists") return m_locked.m_value;
    }

    [[nodiscard]] auto operator*() const -> const T &
    {
      AU_TRUSTED("nobody else reaches the value while this guard exists") return m_locked.m_value;
    }

    [[nodiscard]] auto operator->() -> T *
    {
      AU_TRUSTED("nobody else reaches the value while this guard exists") return &m_locked.m_value;
    }

    [[nodiscard]] auto operator->() const -> const T *
    {
      AU_TRUSTED("nobody else reaches the value while this guard exists") return &m_locked.m_value;
    }

private:
    friend class Locked<T, L>;

    explicit LockGuard(const Locked<T, L> &AU_IN(lock) locked) : m_locked(locked)
    {
      AU_TRUSTED("made to be used by several CPUs")
      {
        if constexpr (HAS_STATE)
          m_state = m_locked.m_lock.acquire();
        else
          m_locked.m_lock.acquire();
      }
    }

    const Locked<T, L> &AU_IN(lock) m_locked;
    State m_state{};
  };

  // A value that only one CPU at a time can use:
  //
  //   constinit const Locked<VectorTable, SpinLock> g_vectors;
  //
  //   auto vectors = g_vectors.lock();
  //   vectors->used[3] = true;
  //
  // The global is const, because lock() gives the right to change the value.
  //
  // Without a name, a guard lives until the end of the whole statement. So never take the same lock twice in one, as
  // in `*g_a.lock() + *g_a.lock()`.
  template<typename T, LockPolicy L>
  class AU_SEND("owns its value", send) AU_SYNC("the lock gives the value to one CPU at a time", send) Locked
  {
public:
    constexpr Locked()
      requires std::default_initializable<T>
    = default;

    constexpr explicit Locked(T value) : m_value(std::move(value))
    {
    }

    ~Locked() = default;
    Locked(const Locked &) = delete;
    auto operator=(const Locked &) -> Locked & = delete;

    [[nodiscard]] auto lock() const -> LockGuard<T, L>
    {
      return LockGuard<T, L>(*this);
    }

private:
    friend class LockGuard<T, L>;

    // Not trusted, so that a lock whose constructor makes no promise is noticed.
    L m_lock{};
    AU_TRUSTED("only reached through a LockGuard, so by the one that holds m_lock") mutable T m_value {};
  };

  // ---- Devices

  // One register of a device. Every read and write happens, once, and in this order with other registers. It is a
  // plain access, so a driver adds the barriers that its CPU needs next to other memory.
  template<typename T>
    requires(std::unsigned_integral<T> && !std::same_as<T, bool>)
  class DeviceRegister
  {
public:
    AU_NEEDS_TRUSTED("a register of this size is mapped at the address as long as this or a copy of it is used")

    constexpr explicit DeviceRegister(std::uintptr_t address) : m_address(address)
    {
    }

    [[nodiscard]] auto read() const -> T
    {
      AU_TRUSTED("whoever made this promised a register") return *reinterpret_cast<const volatile T *>(m_address);
    }

    auto write(T value) const -> void
    {
      AU_TRUSTED("whoever made this promised a register") * reinterpret_cast<volatile T *>(m_address) = value;
    }

    // One read and one write. Something else can change the register in between.
    auto set_bits(T bits) const -> void
    {
      write(static_cast<T>(read() | bits));
    }

    auto clear_bits(T bits) const -> void
    {
      write(static_cast<T>(read() & static_cast<T>(~bits)));
    }

private:
    std::uintptr_t m_address;
  };

  // The registers of one device. Only the place where they are mapped is trusted, and not each register.
  class DeviceMemory
  {
public:
    AU_NEEDS_TRUSTED("`size` bytes of a device are mapped at the address as long as this, a copy or a register is used")

    constexpr DeviceMemory(std::uintptr_t address, std::size_t size) : m_address(address), m_size(size)
    {
    }

    [[nodiscard]] constexpr auto size() const -> std::size_t
    {
      return m_size;
    }

    // Empty if it is not inside, or not aligned.
    template<typename T>
    [[nodiscard]] constexpr auto find_register(std::size_t offset) const -> std::optional<DeviceRegister<T>>
    {
      if (offset > m_size || m_size - offset < sizeof(T) || offset > UINTPTR_MAX - m_address ||
          (m_address + offset) % sizeof(T) != 0)
        return std::nullopt;
      AU_TRUSTED("inside of what the constructor was promised") return DeviceRegister<T>(m_address + offset);
    }

private:
    std::uintptr_t m_address;
    std::size_t m_size;
  };

  // ---- User mode

  template<typename T, typename Space> class UserPointer;

  namespace detail
  {
    template<typename T> struct IsUserPointer : std::false_type
    {
    };

    template<typename T, typename Space> struct IsUserPointer<UserPointer<T, Space>> : std::true_type
    {
    };

    template<typename T> consteval auto is_plain() -> bool;

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunknown-warning-option"
#pragma clang diagnostic ignored "-Wc++26-extensions"

    // Only for its type, and never called.
    template<typename T> AU_TRUSTED("never runs") constexpr auto members_are_plain(const T &object)
    {
      const auto &[... member] = object;
      return std::bool_constant<(is_plain<std::remove_cvref_t<decltype(member)>>() && ...)>{};
    }

#pragma clang diagnostic pop

    template<typename T>
    concept HasMembers = std::is_class_v<T> && std::is_aggregate_v<T> && std::is_trivially_copyable_v<T> &&
                         requires { __builtin_structured_binding_size(T); };

    template<typename T> consteval auto is_plain() -> bool
    {
      if constexpr (std::is_array_v<T>)
        return is_plain<std::remove_all_extents_t<T>>();
      else if constexpr (std::is_integral_v<T>)
        return !std::is_same_v<T, bool>;
      else if constexpr (IsUserPointer<T>::value)
        return true;
      else if constexpr (HasMembers<T>)
        return decltype(members_are_plain(std::declval<const T &>()))::value;
      else
        return false;
    }
  } // namespace detail

  // A number, a UserPointer, or an array or a simple struct of them. Every pattern of bits is a right value of these.
  // It is not for a bool, an enum or a pointer: read a number, check it, and then make the other from it.
  template<typename T>
  concept PlainData = std::same_as<T, std::remove_cv_t<T>> && detail::is_plain<T>();

  // How the kernel reaches the memory of user mode:
  //
  //   struct UserMemory
  //   {
  //     using Status = NTSTATUS;
  //     static auto copy_in(void *to, std::uintptr_t from, std::size_t size, std::size_t align) -> Status;
  //     static auto copy_out(std::uintptr_t to, const void *from, std::size_t size, std::size_t align) -> Status;
  //   };
  //
  // Both have to refuse what is not all memory of user mode, and turn a page fault into a status.
  template<typename S>
  concept UserSpace = requires(void *to, const void *from, std::uintptr_t address, std::size_t n) {
    typename S::Status;
    { S::copy_in(to, address, n, n) } -> std::same_as<typename S::Status>;
    { S::copy_out(address, from, n, n) } -> std::same_as<typename S::Status>;
  };

  // An address that came from user mode. For the kernel it is a number that may be wrong and that may lead to something
  // that changes at any time. So nothing here follows it: copy what is there once, and then check the copy.
  //
  //   Arguments arguments{};
  //   if (const NTSTATUS status = user.copy_in(arguments); status < 0)
  //     return status;
  //
  // It has the size and layout of a pointer, so it can also be a member of a struct that comes from user mode.
  template<typename T, typename Space> class UserPointer
  {
public:
    constexpr UserPointer() = default;

    constexpr explicit UserPointer(std::uintptr_t address) : m_address(address)
    {
    }

    [[nodiscard]] constexpr auto address() const -> std::uintptr_t
    {
      return m_address;
    }

    [[nodiscard]] constexpr auto is_null() const -> bool
    {
      return m_address == 0;
    }

    // If this fails, some of `to` may have been written.
    [[nodiscard]] auto copy_in(T &to) const
      requires(UserSpace<Space> && PlainData<T>)
    {
      AU_TRUSTED("changes only `to`, where every pattern of bits is a right value")
      return Space::copy_in(&to, m_address, sizeof(T), alignof(T));
    }

    [[nodiscard]] auto copy_in(std::span<T> to) const
      requires(UserSpace<Space> && PlainData<T>)
    {
      AU_TRUSTED("changes only `to`, where every pattern of bits is a right value")
      return Space::copy_in(to.data(), m_address, to.size_bytes(), alignof(T));
    }

    // Not for a struct with padding, because what is left of other data in it would reach user mode.
    [[nodiscard]] auto copy_out(const T &from) const
      requires(UserSpace<Space> && PlainData<T>)
    {
      static_assert(std::has_unique_object_representations_v<T>, "this has padding. Give it a member with a name");
      AU_TRUSTED("only reads `from`") return Space::copy_out(m_address, &from, sizeof(T), alignof(T));
    }

    [[nodiscard]] auto copy_out(std::span<const T> from) const
      requires(UserSpace<Space> && PlainData<T>)
    {
      static_assert(std::has_unique_object_representations_v<T>, "this has padding. Give it a member with a name");
      AU_TRUSTED("only reads `from`")
      return Space::copy_out(m_address, from.data(), from.size_bytes(), alignof(T));
    }

    auto operator==(const UserPointer &) const -> bool = default;

private:
    std::uintptr_t m_address = 0;
  };

  // ---- Addresses

  // An address as a number, which cannot be followed. `Kind` keeps the different ones apart.
  template<typename Kind> class Address
  {
public:
    constexpr Address() = default;

    constexpr explicit Address(std::uint64_t value) : m_value(value)
    {
    }

    [[nodiscard]] constexpr auto value() const -> std::uint64_t
    {
      return m_value;
    }

    // `alignment` is a power of two, such as the size of a page.
    [[nodiscard]] constexpr auto is_aligned(std::uint64_t alignment) const -> bool
    {
      return offset_in(alignment) == 0;
    }

    [[nodiscard]] constexpr auto offset_in(std::uint64_t alignment) const -> std::uint64_t
    {
      return m_value & (alignment - 1);
    }

    [[nodiscard]] constexpr auto align_down(std::uint64_t alignment) const -> Address
    {
      return Address(m_value - offset_in(alignment));
    }

    // Empty if the result does not fit.
    [[nodiscard]] constexpr auto try_add(std::uint64_t bytes) const -> std::optional<Address>
    {
      if (bytes > UINT64_MAX - m_value)
        return std::nullopt;
      return Address(m_value + bytes);
    }

    [[nodiscard]] constexpr auto try_align_up(std::uint64_t alignment) const -> std::optional<Address>
    {
      return is_aligned(alignment) ? std::optional(*this) : align_down(alignment).try_add(alignment);
    }

    // How far this is after `start`. Empty if it is before it.
    [[nodiscard]] constexpr auto distance_from(Address start) const -> std::optional<std::uint64_t>
    {
      if (m_value < start.m_value)
        return std::nullopt;
      return m_value - start.m_value;
    }

    constexpr auto operator<=>(const Address &) const = default;

private:
    std::uint64_t m_value = 0;
  };

  using PhysicalAddress = Address<struct Physical>;
  using VirtualAddress = Address<struct Virtual>;
} // namespace au::kernel

// Stops the build if a struct that others share has not the layout that they expect:
//
//   AU_LAYOUT(UNICODE_STRING, 16, (Length, 0), (MaximumLength, 2), (Buffer, 8));
#define AU_LAYOUT(type, size, ...)                                                                                     \
  static_assert(std::is_standard_layout_v<type>, #type " has no fixed layout");                                        \
  static_assert(sizeof(type) == (size), #type " has another size") __VA_OPT__(;)                                       \
      __VA_OPT__(AU_LAYOUT_EXPAND_(AU_LAYOUT_NEXT_(type, __VA_ARGS__)))

#define AU_LAYOUT_PARENS_ ()
#define AU_LAYOUT_EXPAND_(...)                                                                                         \
  AU_LAYOUT_EXPAND3_(AU_LAYOUT_EXPAND3_(AU_LAYOUT_EXPAND3_(AU_LAYOUT_EXPAND3_(__VA_ARGS__))))
#define AU_LAYOUT_EXPAND3_(...)                                                                                        \
  AU_LAYOUT_EXPAND2_(AU_LAYOUT_EXPAND2_(AU_LAYOUT_EXPAND2_(AU_LAYOUT_EXPAND2_(__VA_ARGS__))))
#define AU_LAYOUT_EXPAND2_(...)                                                                                        \
  AU_LAYOUT_EXPAND1_(AU_LAYOUT_EXPAND1_(AU_LAYOUT_EXPAND1_(AU_LAYOUT_EXPAND1_(__VA_ARGS__))))
#define AU_LAYOUT_EXPAND1_(...) __VA_ARGS__
#define AU_LAYOUT_ONE_(member, offset) member, offset
#define AU_LAYOUT_CHECK_(type, pair) AU_LAYOUT_CHECK2_(type, AU_LAYOUT_ONE_ pair)
#define AU_LAYOUT_CHECK2_(type, ...) AU_LAYOUT_CHECK3_(type, __VA_ARGS__)
#define AU_LAYOUT_CHECK3_(type, member, offset)                                                                        \
  static_assert(offsetof(type, member) == (offset), #type "::" #member " is at another place")
#define AU_LAYOUT_NEXT_(type, pair, ...)                                                                               \
  AU_LAYOUT_CHECK_(type, pair) __VA_OPT__(; AU_LAYOUT_AGAIN_ AU_LAYOUT_PARENS_(type, __VA_ARGS__))
#define AU_LAYOUT_AGAIN_() AU_LAYOUT_NEXT_
