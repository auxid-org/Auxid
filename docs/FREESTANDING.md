# libauxid-core: Auxid without an operating system

`libauxid-core` is the part of Auxid that runs with no operating system and no C++ runtime library: in a kernel, a driver, a bootloader or on bare metal. It is `auxid.core`, `auxid.memory` and `auxid.containers`, built from the same sources as `libauxid` with `AUXID_FREESTANDING=1`.

This page is the contract between `libauxid-core` and the environment it runs in. CI enforces it (see [Checks](#checks)).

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
- It carries `AUXID_FREESTANDING=1`, `-ffreestanding` (GCC and Clang, unless the toolchain ships a hosted `std` module that CMake would build with it), `-fno-exceptions`, `-fno-rtti` and `cxx_std_20` to everything that links it. Module interfaces must be imported with the flags they were built with, so the kernel's own target flags (`-mno-red-zone`, `-mcmodel=kernel`, `/kernel`, ...) belong in its toolchain file, where they reach Auxid too.
- A program links `libauxid-core` or `libauxid`, never both: they define the same module names.

## What's in it

| | In `libauxid-core` | Only in `libauxid` |
| --- | --- | --- |
| `auxid.core` | `Result`, `fail`, `panic`, integer types, `construct_at`, `Version`, `build::*` | `Mutex`, `detail::write_stdout`/`write_stderr` |
| `auxid.memory` | `HeapAllocator` (on the hooks below), `ArenaAllocator`, `AllocatorRef`, `StdAllocatorAdapter`, `Box`, `Arc`, `IntrusiveArc` | rpmalloc |
| `auxid.containers` | `String`/`BasicString`, `StringView`, `Option`, `CompactVec`, `TinyVec`, `HashMap`, `HashSet`, `SlotMap`, `SpscQueue`, `Span`, `Pair`, `Error` | `String::format`, `fail(fmt, args...)`, the `std::formatter` specializations, `Vec` (it is `std::vector`), `Error::os_last` |
| Other modules | | `auxid.thread`, `fs`, `time`, `env`, `ipc`, `proc`, `dl`, `test` |

`build::IS_FREESTANDING` is `true` in `libauxid-core`, for code shared between the two.

A kernel brings its own locks, because the right one depends on what the code may block on (a spin lock or a mutex), so `libauxid-core` has none.

## What the environment provides

### Hooks

Declared in [`<auxid/freestanding.hpp>`](../include/auxid/freestanding.hpp), with C linkage, so they can be written in C:

| Hook | Called for |
| --- | --- |
| `void *auxid_heap_alloc(size_t size, size_t align)` | every `HeapAllocator` allocation. Return null on failure. |
| `void *auxid_heap_realloc(void *ptr, size_t old_size, size_t new_size, size_t align)` | `HeapAllocator::realloc`. Return null and keep the old block on failure. |
| `void auxid_heap_free(void *ptr, size_t size, size_t align)` | every `HeapAllocator` free. `HeapAllocator::free(ptr)` passes size 0. |
| `[[noreturn]] void auxid_panic(const char *msg, const char *file, uint32_t line)` | `panic()`, failed `unwrap()`, out of memory and every other bug check. A kernel stops the system here. |
| `uint64_t auxid_random_seed(void)` | each new `HashMap` or `HashSet` that isn't given a seed, against hash flooding. |

`align` is never below `HeapAllocator::natural_align` (`alignof(std::max_align_t)`).

Each hook is called from whatever context the Auxid code runs in. If containers are used at raised IRQL or in an interrupt handler, the heap hooks must work there, or those paths must use an `ArenaAllocator` or another allocator handle instead of the default heap.

### C functions

`memcpy`, `memmove`, `memset`, `memcmp`, `memchr` and `strlen`, declared in `<string.h>`. Compilers emit calls to the first four in freestanding code anyway. Auxid calls them through the compiler builtins, so small fixed-size copies are still inlined under `-ffreestanding`.

### Headers

The sources include only these:

- C++ headers that are freestanding as of C++26: `<algorithm>`, `<atomic>`, `<bit>`, `<compare>`, `<concepts>`, `<cstddef>`, `<cstdint>`, `<expected>`, `<functional>`, `<initializer_list>`, `<iterator>`, `<limits>`, `<memory>`, `<new>`, `<optional>`, `<ranges>`, `<source_location>`, `<span>`, `<string_view>`, `<tuple>`, `<type_traits>`, `<utility>`, `<version>`. Auxid uses only header-only parts of them.
- C headers: `<stddef.h>`, `<stdint.h>` and `<string.h>`.
- Compiler intrinsics: `<emmintrin.h>`, `<arm_neon.h>`, `<wasm_simd128.h>`, `<intrin.h>`.

The standard library's headers have their own needs. libc++ (LLVM 23) also needs, for the headers above:

- a `__config_site` with threads, localization, wide characters, the filesystem and the random device turned off, and no vendor availability markup;
- `mbstate_t` from `<wchar.h>`, `EOF` from `<stdio.h>` and `time_t` from `<time.h>`: declarations only.

### Runtime support

None from the C++ runtime: no `operator new` or `delete`, no `__cxa_*` functions (no static constructors, destructors or guarded statics), no thread-local storage, no RTTI and no exceptions. The compiler's own support library (libgcc or compiler-rt builtins) may be needed for things like 128-bit division, as for any freestanding code.

## Behaviour that differs from libauxid

- **Heap.** `HeapAllocator` calls the hooks. libauxid's guarantee that any thread may allocate, including threads Auxid didn't create, becomes the hooks' to give.
- **Errors allocate.** `Error` keeps its message in a `String` on the default heap, so `fail("...")` allocates. On paths that must not allocate, use `ResultT<T, E>` with an `E` that holds only a code, such as an `NTSTATUS` or an `i32`.
- **SIMD.** The hash tables' SSE2 or NEON probe is used only when the compiler is allowed vector registers. Kernels built with `-mno-sse2` or `-mgeneral-regs-only` get the scalar probe automatically. `AUXID_DISABLE_HASHMAP_SIMD` still forces it.
- **No format.** Without `<format>`, `Error::describe()` still renders `domain/code: message`; it no longer uses `String::format`, in either library.

## Checks

Three CTest tests run in every hosted build with GCC or Clang:

| Test | Checks |
| --- | --- |
| `FreestandingSmoke` | [tests/freestanding/smoke.cpp](../tests/freestanding/smoke.cpp), built against `libauxid-core`, runs on hooks written over the host C library ([runner.c](../tests/freestanding/runner.c)). It fails on any failed check, a leaked heap block, or a hash table that didn't ask for a seed. |
| `FreestandingSymbols` | The smoke object and `libauxid-core` together reference no symbol beyond the hooks, the C functions above and compiler support routines. Skipped under sanitizers, which add their own runtime. |
| `FreestandingHeaders` | Each `libauxid-core` source, preprocessed as `libauxid-core` builds it, includes only the headers listed above. On Clang this includes headers an earlier include already pulled in; GCC reports first inclusions only. |

MSVC builds compile `libauxid-core` and run `FreestandingSmoke`, but not the other two.

`libauxid-core` and the smoke test were also cross-compiled with Clang 23 for `x86_64-unknown-none-elf` with `-mcmodel=kernel -mno-red-zone -fno-pic`, with and without SSE, against libc++ headers configured as above. That build isn't in CI: it needs a configured libc++ for the target.
