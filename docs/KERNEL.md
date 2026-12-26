# Auxid in a kernel or a driver

[FREESTANDING.md](FREESTANDING.md) says what `libauxid-core` needs from a kernel. This page is about writing the kernel itself: what a failed check does there, and types for what every kernel has. The examples come from code that passes in the Strict profile.

## Failed checks are CPU traps

Auxid checks arithmetic and array indexes, also in the code that links it. A check that fails does **not** call `auxid_panic`. It runs an instruction that no right program runs, so the exception handler of the kernel sees it:

| | x86-64 | AArch64 |
| --- | --- | --- |
| Arithmetic or an array index | `ud1l N(%eax), %eax`: invalid opcode (vector 6) | `brk #0x5500 + N` |
| The standard library's own checks, if they are on | `ud2`: invalid opcode (vector 6) | `brk #0x1` |

`N` says what went wrong. These are the ones that Auxid turns on:

| N | |
| --- | --- |
| `0x00` | an addition overflowed |
| `0x03` | a division by zero, or one that overflowed |
| `0x05` | a number with a point does not fit into the integer |
| `0x0C` | a multiplication overflowed |
| `0x0D` | a negation overflowed |
| `0x12` | an array index is outside |
| `0x14` | a shift is too far |
| `0x15` | a subtraction overflowed |

**The handler must stop the system.** The program is wrong, and the destructors between the check and the handler did not run. If it turns the trap into an error status, or unwinds, a lock can stay taken and a guard can stay in place, and the kernel goes on like that. There are two things to look out for:

- On AArch64, `brk` looks like a breakpoint. Do not skip these numbers as if a debugger had set them.
- A handler that turns exceptions into a status, such as `__except` around a system call, must let these through to the code that stops the system.

```cpp
[[nodiscard]] auto what_failed(std::uint32_t number) -> std::string_view
{
  switch (number)
  {
  case 0x00: return "an addition overflowed";
  case 0x03: return "a division by zero, or one that overflowed";
  case 0x05: return "a number does not fit into the integer";
  case 0x0C: return "a multiplication overflowed";
  case 0x0D: return "a negation overflowed";
  case 0x12: return "an array index is outside";
  case 0x14: return "a shift is too far";
  case 0x15: return "a subtraction overflowed";
  default: return "a check failed";
  }
}

// AArch64: the number of a check, from the syndrome register, if a brk instruction is what stopped the CPU.
[[nodiscard]] auto failed_check(std::uint64_t syndrome) -> std::optional<std::uint32_t>
{
  const std::uint64_t comment = syndrome & 0xFFFF;
  if ((syndrome >> 26) != 0x3C || (comment & 0xFF00) != 0x5500)
    return std::nullopt;
  return static_cast<std::uint32_t>(comment & 0xFF);
}
```

**A division by zero** no longer reaches the exception for division on x86-64, because the check comes first.

**Turning it off:** `AUXID_CHECKED_ARITHMETIC=OFF` for the whole build. For one file, such as one that is built to fault in a test:

```cmake
set_source_files_properties(faults_on_purpose.cpp PROPERTIES COMPILE_OPTIONS "-fno-sanitize=all")
```

`AUXID_STDLIB_HARDENING` does nothing for `libauxid-core`. A kernel with libc++ can define `_LIBCPP_HARDENING_MODE=_LIBCPP_HARDENING_MODE_FAST` in its toolchain file, and then a `std::span` stops the system at a wrong index too. That mode only uses the traps above, and calls nothing.

`auxid_panic` is for what the program notices itself. Strict code may call it with literals.

## Types that need no library

Two plain headers, for files that cannot `import auxid`, for example because of `__try`. They need no part of the library to be linked.

### `<auxid/bytes.hpp>`

Numbers from file formats, packets and firmware tables, without a cast. The byte order is in each name.

```cpp
auto parse(std::span<const std::uint8_t> data) -> std::optional<Header>
{
  au::bytes::Reader reader(data);
  const auto size = reader.read_le<std::uint32_t>();
  const auto kind = reader.read_be<std::uint16_t>();
  if (!size || !kind)
    return std::nullopt;
  const auto body = reader.take(*size);
  if (!body || !reader.is_at_end())
    return std::nullopt;
  return Header{*size, *kind};
}
```

`load_le<T, At>` reads at a fixed place of a buffer with a fixed size, and the compiler checks that it fits. `try_load_le<T>(data, at)` is for any other place. `Writer` is the same for output.

### `<auxid/kernel.hpp>`

| | |
| --- | --- |
| `Locked<T, Lock>` | A value behind the kernel's own lock. The lock is the only way to it |
| `DeviceMemory`, `DeviceRegister<T>` | The registers of a device. Only the place where they are mapped is trusted |
| `UserPointer<T, Space>` | An address from user mode. It can only be copied from and to |
| `PhysicalAddress`, `VirtualAddress` | Two types, so that nobody mixes them up |
| `AU_LAYOUT` | Stops the build if a struct has another layout |

**A lock** derives from `ExclusiveLock`. Its constructor is the promise that it works, and the one place that is trusted:

```cpp
class SpinLock final : public au::kernel::ExclusiveLock
{
public:
  AU_TRUSTED("only one CPU gets out of acquire() until release()") constexpr SpinLock() {}

  auto acquire() const -> Irql;             // What release() needs, or void
  auto release(Irql before) const -> void;
};

constinit const au::kernel::Locked<VectorTable, SpinLock> g_vectors;

auto take_vector(std::uint8_t vector) -> bool
{
  auto vectors = g_vectors.lock();
  if (vectors->used[vector])
    return false;
  vectors->used[vector] = true;
  return true;
}
```

The global is `const`, because `lock()` is what gives the right to change the value. Nothing finds a lock that is taken twice on one CPU, or two locks in the wrong order, so `acquire()` should stop the system in the first case. A guard without a name lives until the end of its statement, so do not take the same lock twice in one.

**User mode.** The kernel says once how it copies, and refuses there what is not all memory of user mode. After that, every use is Strict:

```cpp
auto service(std::uintptr_t address) -> NTSTATUS
{
  Arguments arguments{};
  if (const NTSTATUS status = User<Arguments>(address).copy_in(arguments); status < 0)
    return status;
  // Check the copy, and use only the copy. What is in user mode can change at any time.
}
```

`T` has to be made of integers and other `UserPointer`s, because user mode can send every pattern of bits, and not each is a `bool` or an enum. `copy_out` refuses a struct with padding, because old data of the kernel could leave with it.

## Layouts that others share

- **A struct that both sides have in memory**, such as one of a system call: a plain struct and `AU_LAYOUT`.
  ```cpp
  AU_LAYOUT(Text, 16, (size, 0), (most, 2), (reserved, 4), (data, 8));
  ```
- **A format in a buffer**, such as a file, a packet or a table: read it with `bytes::Reader` into a struct with your own layout. A packed struct over a buffer is refused in Strict, because its members are not aligned and nothing checks the size.
- **A union** becomes a `std::variant` in the kernel, and is read from the bytes at the border, once what tells the cases apart is known.

## Code that may only run at some interrupt level

Neither the compiler nor the validator knows about interrupt levels, but a token can carry them. Code that may sleep asks for one, and what raises the level borrows it:

```cpp
// Shows that the code may sleep. Only the places where the system starts code at this level make one.
class MaySleep final
{
public:
  AU_NEEDS_TRUSTED("the caller runs at a level where it may sleep") constexpr MaySleep() {}
  MaySleep(const MaySleep &) = delete;
  auto operator=(const MaySleep &) -> MaySleep & = delete;
  ~MaySleep() = default;
};

class [[nodiscard]] AU_LIFETIME(token) RaisedLevel final
{
public:
  explicit RaisedLevel(MaySleep &AU_IN(token) at) : m_at(at) {} // Raise it here,
  ~RaisedLevel() {}                                             // and lower it here.
  RaisedLevel(const RaisedLevel &) = delete;
  auto operator=(const RaisedLevel &) -> RaisedLevel & = delete;

private:
  [[maybe_unused]] MaySleep &AU_IN(token) m_at;
};

auto read_file(MaySleep &at) -> int;

auto wrong(MaySleep &at) -> int
{
  const RaisedLevel raised(at);
  return read_file(at); // refused: invalidated-borrow
}
```

Auxid's containers allocate with the hooks of the kernel. If those do not work in an interrupt handler, use an `ArenaAllocator` there, or memory that was reserved before. `try_make_box` and the `try_` functions of the containers report that there is no memory, and do not stop the system.

## Lists through the objects themselves

A kernel often keeps an object in a list by a link inside of the object. Keep the pointers in one small class with trusted code. Two rules make it right to use from Strict: a link cannot be copied or moved, and it leaves its list in its destructor.

```cpp
class ListLink final
{
public:
  constexpr ListLink() = default;
  ListLink(const ListLink &) = delete;
  auto operator=(const ListLink &) -> ListLink & = delete;

  ~ListLink()
  {
    unlink();
  }

  auto unlink() -> void
  {
    if (m_next == nullptr)
      return;
    AU_TRUSTED("the neighbours are linked, so they still exist")
    {
      m_next->m_previous = m_previous;
      m_previous->m_next = m_next;
    }
    m_next = nullptr;
    m_previous = nullptr;
  }

private:
  friend class LinkList;
  AU_TRUSTED("null, or a linked neighbour, which leaves before it ends") ListLink *m_next = nullptr;
  AU_TRUSTED("null, or a linked neighbour, which leaves before it ends") ListLink *m_previous = nullptr;
};
```

If several CPUs use the list, the list and all links in it belong to one lock, also for the destructor.
