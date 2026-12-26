# libauxid-core: Auxid without an operating system

`libauxid-core` is the part of Auxid that runs with no operating system and no C++ runtime library: in a kernel, a driver, a bootloader or on bare metal. It is `auxid.core`, `auxid.memory` and `auxid.containers`, built from the same sources as `libauxid` with `AUXID_FREESTANDING=1`.

This page is the contract between `libauxid-core` and the environment it runs in. CI enforces it (see [Checks](#checks)). [KERNEL.md](KERNEL.md) is about the kernel's own code: failed checks, locks, device registers and data from user mode.

## Building it

Add Auxid to the kernel's CMake build with only the freestanding library:

```cmake
set(Auxid_BUILD_HOSTED OFF CACHE BOOL "" FORCE)
add_subdirectory(third_party/Auxid)

add_library(kernel_cxx OBJECT scheduler.cpp)
set_target_properties(kernel_cxx PROPERTIES CXX_SCAN_FOR_MODULES ON)
target_link_libraries(kernel_cxx PRIVATE libauxid-core)
```

```cpp
#include <auxid/macros.hpp>

import auxid;   // auxid.core, auxid.memory and auxid.containers

using namespace au;
```

- `Auxid_BUILD_HOSTED=OFF` builds `libauxid-core` and nothing else: no `libauxid`, no tests, no threads library. With it ON (the default), both libraries are built.
- `libauxid-core` is always a static library.
- It carries `AUXID_FREESTANDING=1`, `-ffreestanding` (not with Clang-CL, and not when the toolchain ships a hosted `std` module that CMake would build with it), `-fno-exceptions`, `-fno-rtti` and `cxx_std_20` to everything that links it. Module interfaces must be imported with the flags they were built with, so the kernel's own target flags (`-mno-red-zone`, `-mcmodel=kernel`, `/kernel`, ...) belong in its toolchain file, where they reach Auxid too.
- A program links `libauxid-core` or `libauxid`, never both: they define the same module names.

## What's in it

| | In `libauxid-core` | Only in `libauxid` |
| --- | --- | --- |
| `auxid.core` | `Result`, `fail`, `panic`, integer types, `Atomic`, `Cell`, `construct_at`, `Version`, `build::*` | `Mutex`, `RawMutex`, `ConditionVariable`, `detail::write_stdout`/`write_stderr` |
| `auxid.memory` | `HeapAllocator` (on the hooks below), `ArenaAllocator`, `AllocatorRef`, `StdAllocatorAdapter`, `Box`, `Arc`, `IntrusiveArc` | rpmalloc |
| `auxid.containers` | `String`/`BasicString`, `String::format`, `fail(fmt, args...)`, `StringView`, `Option`, `Vec` (a `CompactVec`, see below), `CompactVec`, `TinyVec`, `HashMap`, `HashSet`, `SlotMap`, `SpscQueue`, `Span`, `Pair`, `Error` | `Error::os_last` |
| Other modules | | `auxid.thread`, `fs`, `time`, `env`, `ipc`, `proc`, `dl`, `test` |

`build::IS_FREESTANDING` is `true` in `libauxid-core`, for code shared between the two.

### `Vec`

In `libauxid`, `Vec<T>` is `std::vector`. `<vector>` isn't freestanding, so in `libauxid-core` `Vec<T>` is a `CompactVec` with a `usize` index, on `HeapAllocator` or the allocator handle you give it. Code that sticks to `push_back`, `emplace_back`, `pop_back`, `back`, `operator[]`, `data`, `size`, `empty`, `clear`, `reserve`, `resize` and range-for builds against either library. `std::vector`'s `insert`, `erase` and iterator-taking constructors are `libauxid` only.

### `String::format`

`String::format(fmt, args...)`, `fail(fmt, args...)` and, in `libauxid`, the `Logger` format with {fmt} 12.2.1, in both libraries. It's vendored unmodified in `include/auxid/vendor/fmt` under its MIT license. `String`, `StringView` and `Error` format like `string_view`, width, fill and precision included.

- **Your own types** need an `fmt::formatter` specialization, the same one for both libraries. Include `<auxid/format.hpp>` for it, never fmt's headers directly: it fixes fmt's configuration, which every file has to share. A `parse` and a `format`, or deriving from the `string_view` formatter as Auxid's do.
- **What `libauxid-core` leaves out of fmt:** printing (`fmt::print` and anything taking a `FILE*`), `fmt::format` and `fmt::to_string` (they return `std::string`), locale-dependent output (`{:L}`) and `fmt::system_error`. Calling one panics with a message naming it. `String::format` never does.
- **Errors.** An invalid format string, or an argument that doesn't fit it, panics through `auxid_panic` in `libauxid-core`, and reports and aborts in `libauxid` (no exceptions in either). Treat runtime format strings as trusted.
- **Floating-point registers.** fmt's argument handling passes `float` and `double` values whether or not one is formatted, so `String::format` needs floating-point registers. Where the compiler may not use them (x86-64 `-mno-sse`, AArch64 `-mgeneral-regs-only`), `AUXID_HAS_FP_REGISTERS` is 0, fmt isn't included, and calling `String::format` stops the build with a message saying so. The rest of `libauxid-core` is unaffected.
- **Heap.** `String::format` writes straight into the `String`. fmt allocates on its own only for very long float conversions, past 500 characters, through `auxid_heap_alloc` and `auxid_heap_free`.
- **Known upstream bug.** fmt 12.2.1 drops a digit from fixed-notation floats printed with 767 or more decimal places. It's fixed in fmt after 12.2.1.

In `libauxid-core`, fmt's hosted parts (the `std::string`, `FILE*`, `std::system_error` and `<cmath>` code) compile against stand-ins in [`include/auxid/format.hpp`](../include/auxid/format.hpp) instead of a patch. The header explains how. fmt's non-template functions are compiled once, into each library, from `src/cpp/auxid-fmt.cpp`.

A kernel brings its own locks, because the right one depends on what the code may block on (a spin lock or a mutex), so `libauxid-core` has none. `Locked<T, Lock>` of `<auxid/kernel.hpp>` puts a value behind one.

## What the environment provides

### Hooks

Declared in [`<auxid/freestanding.hpp>`](../include/auxid/freestanding.hpp), with C linkage, so they can be written in C:

| Hook | Called for |
| --- | --- |
| `void *auxid_heap_alloc(size_t size, size_t align)` | every `HeapAllocator` allocation. Return null on failure. |
| `void *auxid_heap_realloc(void *ptr, size_t old_size, size_t new_size, size_t align)` | `HeapAllocator::realloc`. Return null and keep the old block on failure. |
| `void auxid_heap_free(void *ptr, size_t size, size_t align)` | every `HeapAllocator` free. `HeapAllocator::free(ptr)` passes size 0. |
| `[[noreturn]] void auxid_panic(const char *msg, const char *file, uint32_t line)` | `panic()`, failed `unwrap()`, out of memory and every other bug check, including `AU_REQUIRES` and `AU_ASSERT` if `RIGID_RUNTIME_VALIDATION` is defined. A kernel stops the system here. |
| `uint64_t auxid_random_seed(void)` | each new `HashMap` or `HashSet` that isn't given a seed, against hash flooding. |

`align` is never below `HeapAllocator::natural_align` (`alignof(std::max_align_t)`).

Each hook is called from whatever context the Auxid code runs in. If containers are used at raised IRQL or in an interrupt handler, the heap hooks must work there, or those paths must use an `ArenaAllocator` or another allocator handle instead of the default heap.

### C functions

`memcpy`, `memmove`, `memset`, `memcmp`, `memchr` and `strlen`, declared in `<string.h>`. Compilers emit calls to the first four in freestanding code anyway. Auxid calls them through the compiler builtins, so small fixed-size copies are still inlined under `-ffreestanding`.

### Headers

The sources include only these:

- C++ headers that are freestanding as of C++26: `<algorithm>`, `<atomic>`, `<bit>`, `<compare>`, `<concepts>`, `<cstddef>`, `<cstdint>`, `<expected>`, `<functional>`, `<initializer_list>`, `<iterator>`, `<limits>`, `<memory>`, `<new>`, `<optional>`, `<ranges>`, `<source_location>`, `<span>`, `<string_view>`, `<tuple>`, `<type_traits>`, `<utility>`, `<version>`. Auxid uses only header-only parts of them.
- C headers: `<float.h>`, `<limits.h>`, `<stddef.h>`, `<stdint.h>` and `<string.h>`.
- Compiler intrinsics: `<emmintrin.h>`, `<arm_neon.h>`, `<wasm_simd128.h>`, `<intrin.h>`.

The vendored {fmt} headers are held to the same list, through `format.hpp`.

The standard library's headers have their own needs. libc++ (LLVM 23) also needs, for the headers above:

- a `__config_site` with threads, localization, wide characters, the filesystem and the random device turned off, and no vendor availability markup;
- `mbstate_t` from `<wchar.h>`, `EOF` from `<stdio.h>` and `time_t` from `<time.h>`: declarations only.

### Runtime support

None from the C++ runtime: no `operator new` or `delete`, no `__cxa_*` functions (no static constructors, destructors or guarded statics), no thread-local storage, no RTTI and no exceptions. The compiler's own support library (libgcc or compiler-rt builtins) may be needed for things like 128-bit division, as for any freestanding code. On targets where `long double` is a 128-bit software type (AArch64, WebAssembly), `String::format` also uses its soft-float routines (`__netf2`, `__trunctfdf2` and so on); x86-64 needs none. On MSVC-ABI targets (MSVC, clang-cl, `*-windows-msvc`), the compiler references `_fltused` from any object that uses floating point; without the CRT, define it yourself (`extern "C" int _fltused = 0;`), as UEFI code does. MSVC builds of libauxid-core also add `/utf-8` to their importers' flags, which fmt requires.

## Behaviour that differs from libauxid

- **Failed checks of arithmetic and array indexes** are CPU traps, which the exception handler of the kernel must stop on. It has to tell them from others, see [KERNEL.md](KERNEL.md#failed-checks-are-cpu-traps).
- **Heap.** `HeapAllocator` calls the hooks. libauxid's guarantee that any thread may allocate, including threads Auxid didn't create, becomes the hooks' to give.
- **Errors allocate.** `Error` keeps its message in a `String` on the default heap, so `fail("...")` allocates. On paths that must not allocate, use `ResultT<T, E>` with an `E` that holds only a code, such as an `NTSTATUS` or an `i32`.
- **SIMD.** The hash tables' SSE2 or NEON probe is used only when the compiler is allowed vector registers. Kernels built with `-mno-sse2` or `-mgeneral-regs-only` get the scalar probe automatically. `AUXID_DISABLE_HASHMAP_SIMD` still forces it.
- **Format.** The same {fmt}, without its printing and `std::string` functions, as described above. `Error::describe()` builds its text by hand, so it renders `domain/code: message` the same way in both libraries, even without floating-point registers.

## Checks

Three CTest tests run in every hosted build with Clang (not Clang-CL):

| Test | Checks |
| --- | --- |
| `FreestandingSmoke` | [tests/freestanding/smoke.cpp](../tests/freestanding/smoke.cpp), built against `libauxid-core`, runs on hooks written over the host C library ([runner.c](../tests/freestanding/runner.c)). It fails on any failed check, a leaked heap block, or a hash table that didn't ask for a seed. |
| `FreestandingSymbols` | The smoke object and `libauxid-core` together reference no symbol beyond the hooks, the C functions above and compiler support routines. Skipped under sanitizers, which add their own runtime. |
| `FreestandingHeaders` | Each `libauxid-core` source, preprocessed as `libauxid-core` builds it, includes only the headers listed above, and so do the Auxid and {fmt} headers it includes, at any depth. This includes headers an earlier include already pulled in. |

Clang-CL builds compile `libauxid-core` and run `FreestandingSmoke`, but not the other two.

`libauxid-core` and the smoke test were also cross-compiled with Clang 23 for `x86_64-unknown-none-elf` (`-mcmodel=kernel -mno-red-zone -fno-pic`) and `aarch64-unknown-none-elf`, each with and without floating-point registers, against libc++ headers configured as above, and passed the symbol check. That build isn't in CI: it needs a configured libc++ for the target.
