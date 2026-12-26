<div align="center">
  <img src="logo.png" alt="Auxid Logo" width="190" style="border-radius: 1.15rem;"/>
  <br/>

  <img src="https://img.shields.io/badge/license-Apache_2.0_OR_MIT-darkblue.svg" alt="License"/>
  <img src="https://img.shields.io/badge/standard-C%2B%2B20-darkred.svg" alt="C++ Standard"/>
  <img src="https://img.shields.io/badge/compiler-Clang%2021%2B-darkgreen.svg" alt="Compiler"/>
  <img src="https://img.shields.io/badge/platforms-Linux | Windows | macOS | WASM-darkslateblue.svg" alt="Platforms"/>

  <p style="padding-top: 0.2rem;">
    <b>Auxid: The Rigid C++ Platform.</b>
  </p>
</div>

Auxid is a C++20 library for writing programs the [Rigid C++](https://github.com/I-A-S/Rigid-Cpp) way: no exceptions, no RTTI, and explicit allocators. You get all of it from one `import auxid;`.

It keeps the parts of the standard library that already fit those rules and replaces the parts that don't. `Vec` is `std::vector` with an Auxid allocator, and `Span` and `Pair` are the standard types. Node-based maps, hidden global-heap use and throwing I/O are replaced. We call that split the Pragmatic STL Pact.

## Use of AI in Auxid

Auxid is IASoft's effort to build a platform that lets AI agents write safer and more stable code. **Human engineers make the design and architectural decisions and direct the agents that write the actual code.** As our [AI-Human Map](AI-Human-Map.md) shows, **most of Auxid was written this way: by agents, led by IASoft engineers.**

We're watching with curiosity how AI is shaping our industry. It's already a core part of software engineering, and we seem to be heading towards a future where agents write most production code.

## Status

Auxid is young. Its versions still start with 0, and a new one can change the API, so pin a release tag. The [release notes](https://github.com/auxid-org/libauxid/releases) say what changed.

## Quick start

You need CMake 3.28 or newer and Clang or Clang-CL 21 or newer. A new release of Auxid can ask for a newer one. On Windows, the newest Visual Studio needs Clang 22 or newer. GCC and Microsoft's `cl` aren't supported, but on Windows, code built with Clang links with the same Windows libraries. With Clang-CL, use Ninja and CMake 4.4 or newer, because CMake can't build modules for it from Visual Studio projects.

```cmake
cmake_minimum_required(VERSION 3.28)
project(my_app CXX)

include(FetchContent)

FetchContent_Declare(
  auxid
  GIT_REPOSITORY https://github.com/auxid-org/libauxid.git
  GIT_TAG        v0.x.y  # pin a release tag, don't track main
)
FetchContent_MakeAvailable(auxid)

auxid_setup_project()

add_executable(my_app main.cpp)
set_target_properties(my_app PROPERTIES CXX_SCAN_FOR_MODULES ON)
target_link_libraries(my_app PRIVATE libauxid)
```

`main.cpp`, which finds the size of the largest file in a directory:

```cpp
#include <auxid/macros.hpp>

import auxid;

using namespace au;

auto largest_file(const filesystem::Path &dir) -> Result<u64>
{
  u64 largest = 0;
  auto it = AU_TRY(filesystem::make_directory_iterator(dir));
  while (it != filesystem::DirectoryIterator{})
  {
    auto is_file = AU_TRY(filesystem::is_regular_file(it->path()));
    if (is_file)
    {
      auto size = AU_TRY(filesystem::file_size(it->path()));
      largest = size > largest ? size : largest;
    }
    AU_TRY_DISCARD(filesystem::advance(it));
  }
  return largest;
}

auto main() -> int
{
  auxid::MainThreadGuard guard;
  Logger &log = auxid::get_thread_logger();

  auto largest = largest_file(".");
  if (largest.is_err())
  {
    log.error("{}", largest.unwrap_err().describe());
    return 1;
  }
  log.info("largest file: {} bytes", largest.unwrap());
  return 0;
}
```

Nothing here throws. Each filesystem call returns a `Result`, and `AU_TRY` either gives you the value or returns the error to the caller. It is an expression, so it also works as an argument or in a condition. `MainThreadGuard` sets up the heap and the logger for the main thread. Threads made with `Thread::create` set themselves up.

### Things to know before you link it

- `libauxid` passes `-fno-exceptions` and `-fno-rtti` (`/EHs-c-` and `/GR-` with Clang-CL) to every target that links it.
- Auxid builds as C++20 unless you ask for something newer. Auxid and your code must use the same standard, so set `CMAKE_CXX_STANDARD` before `FetchContent_MakeAvailable`.
- `auxid_setup_project()` turns CMake's module scanning off by default, which is why the target above turns it back on.
- AppleClang doesn't work. Use Homebrew LLVM on macOS.
- Added with `FetchContent` or `add_subdirectory`, Auxid doesn't install anything. If your project installs a target that links Auxid, `set(Auxid_INSTALL ON)` before adding it. Auxid then installs itself and its `Auxid` CMake package, and your exported targets refer to `Auxid::libauxid` or `Auxid::libauxid-core`. Your package config calls `find_dependency(Auxid)`. Don't add Auxid's targets to your own `install(TARGETS)`. A target that writes `import auxid;` should link `Auxid::libauxid` or `Auxid::libauxid-core` itself: CMake doesn't build an installed package's modules for targets that only get it through another library.

## What's in it

**Errors.** Functions that can fail return `Result<T>`. Bugs call `panic()`, which prints the location and aborts. `Result` converts to and from `std::expected` when your standard library has it (C++23).

**Running out of memory** ends the program, unless you use the functions that start with `try_`: `try_reserve`, `try_push_back`, `try_append` and `try_insert` return an error with `ErrorDomain::Memory`, and the container keeps its contents. After `try_reserve(n)`, the usual functions need no memory until there are `n` elements. `CompactVec`, `String`, `HashMap`, `HashSet` and `SlotMap` have them. `Vec` is `std::vector`, so for it they are functions of their own: `try_reserve(vec, n)` and `try_push_back(vec, value)`. Copying an element, or making a `String` from text, can still end the program. On Linux, a program can also be ended by the system later, when it first writes to memory that it was promised.

**Arithmetic.** An overflow ends the program. For numbers that come from outside, `checked_add`, `checked_sub`, `checked_mul`, `checked_div`, `checked_rem` and `checked_cast<u32>(x)` return an error instead: `const u32 bytes = AU_TRY(checked_mul(count, 16));`

**Callbacks.** `Function<auto(StringView)->bool>` owns a lambda, or anything else that can be called like that. It can be moved but not copied, so the lambda may own a `Box` or a file. A `SendFunction` can also go to another thread. The validator refuses a lambda that borrows from a variable, or that keeps a borrow of what it is called with, because the type of a callback hides both.

**Text.** A `String` turns into a `StringView` by itself, so functions that only read text should take a `StringView`.

**Fuzzing.** `AU_FUZZ_TARGET(bytes) { ... }` is the entry point for libFuzzer, and passes a `Span<const u8>` instead of a pointer. Strict code can use it.

**Threads.** An `Arc<T>` only gives `const` access, because another owner could be reading at the same time. To share something that changes, put it in a `Mutex<T>`, which gives out its value only while it is locked:

```cpp
const auto names = make_arc<Mutex<Vec<String>>>();
auto thread = AU_TRY(Thread::create([names]() -> void { names->lock()->push_back(String("Ada")); }));
```

`get_mut()` changes the value of an `Arc` that has no other owner. `RawMutex` is a lock without a value, for `LockGuard`.

**Memory.** The default heap is [rpmalloc](https://github.com/mjansson/rpmalloc), and it works from any thread, including ones Auxid didn't create. The `malloc`, `free` and `new` of your program stay as they are. Pass `-DAUXID_OVERRIDE_MALLOC=ON` to have rpmalloc take them over on Linux and Windows, which suits a program and not a library that others link. Call it directly as `HeapAllocator::alloc(n)` and `HeapAllocator::free(p)`. A block allocated with a larger alignment goes back through `free(p, size, align)`. `ArenaAllocator` hands out memory from a buffer you own. `Box`, `Arc` and `IntrusiveArc` are the smart pointers. A `DynBox<Shape>` owns any class derived from `Shape`, and a `Box<Circle>` turns into one. The base class needs no virtual destructor.

**Containers.** `HashMap` and `HashSet` use SwissTable-style probing, with SSE2, NEON and WASM SIMD paths. `String` keeps short text inline. `CompactVec` and `TinyVec` use 32-bit and 16-bit sizes. There are also `SlotMap`, `Option` and a lock-free single-producer queue, `SpscQueue`. The iterators work with standard algorithms, so `std::ranges::sort` on a `Vec<i32>` or a `String` does what you'd expect. `sort`, `sort_by` and `sort_unique` take a whole container, and stay inside it even if a comparison contradicts itself.

**One of several types.** `match(shape, cases...)` calls the case for the type that a `Variant` (which is `std::variant`) holds. A missing case, or two for one type, does not compile:

```cpp
const f64 area = match(
    shape, [](const Circle &c) -> f64 { return 3.14159 * c.radius * c.radius; },
    [](const Square &s) -> f64 { return s.side * s.side; });
```

**Two parts at once.** `with_two_elements(accounts, from, to, [&](Account &a, Account &b) -> void {...})` gives two different elements to change together, and `with_split_at(items, count, ...)` the first `count` and the rest. A `Cell<T>` is a small value that `const` functions of one thread may change too, with `get()` and `set(x)`.

**Bounds.** `[]`, `back()`, and `*` and `->` on an `Option` stop the program instead of reading what is not there, in release builds too. Where a check costs too much, `get_unchecked(i)` on `StringView`, `CompactVec` and `TinyVec` leaves it out. The marks in [macros.hpp](include/auxid/macros.hpp) tell a checker to only accept it in `AU_UNSAFE` code, like the other functions marked `AU_NEEDS_TRUSTED`. A build with `RIGID_RUNTIME_VALIDATION` defined checks it anyway, to find mistakes in tests.

**Other compilers and languages.** A library built on Auxid can have a C API, which works from GCC, Microsoft's `cl` and other languages. `import auxid.capi;` has the parts that every such API needs, and the CMake function `auxid_add_c_library` builds the shared library. See [docs/C-API.md](docs/C-API.md). `auxid_install_cpp_library` installs a C++ library whose headers don't show Auxid, for programs built with GCC or Clang: [docs/CPP-LIBRARY.md](docs/CPP-LIBRARY.md).

**The operating system.** Time, environment variables, pipes and local sockets, single-instance locks, child processes, and dynamic libraries. The rules are the same on every platform and written down in [docs/OS-CONTRACT.md](docs/OS-CONTRACT.md). An operation the platform can't do returns an error.

### Arenas

An arena can't be copied. Containers share one through a handle, `AllocatorRef`:

```cpp
using ArenaRef = memory::AllocatorRef<memory::ArenaAllocator>;

alignas(16) static u8 buffer[4096];
memory::ArenaAllocator arena(buffer);

{
  ArenaRef ref(arena);
  Vec<i32, ArenaRef> ids(ref);
  BasicString<ArenaRef> name(StringView("player"), ref);
  ids.push_back(1);
}
arena.clear();
```

The buffer, the arena and its handles have lifetimes, so the validator refuses code that clears an arena, or lets go of its buffer, while something in it is still used. Debug builds also panic if a handle is alive then. Handles stored inside the arena's own buffer don't count, so you can build objects in an arena and drop them all with `clear()`.

### Modules

`import auxid;` brings in every module below except `auxid.capi` and `auxid.test`.

| Module | Contents |
| --- | --- |
| [`auxid.core`](src/ixx/auxid-core.ixx) | `u8` to `u64`, `f32`, `f64`, `usize`, `Result`, `panic`, `Mutex`, `RawMutex`, `ConditionVariable` |
| [`auxid.memory`](src/ixx/auxid-memory.ixx) | `HeapAllocator`, `ArenaAllocator`, `AllocatorRef`, `StdAllocatorAdapter`, `Box`, `DynBox`, `Arc`, `IntrusiveArc`, `Function`, `SendFunction`, `constant_time_equal`, `secure_zero` |
| [`auxid.containers`](src/ixx/auxid-containers.ixx) | Strings, vectors, hash containers, `SlotMap`, `Option`, `Pair`, `Span`, `SpscQueue`, `Error`, `checked_add` and the like, `Guid`, `ascii` |
| [`auxid.thread`](src/ixx/auxid-thread.ixx) | `Thread`, `JThread`, `LockGuard`, `Logger`, thread setup |
| [`auxid.fs`](src/ixx/auxid-fs.ixx) | `std::filesystem` calls that return `Result`, and `read_file`, `write_file` and `append_file` |
| [`auxid.time`](src/ixx/auxid-time.ixx) | `monotonic_ns`, `wall_unix_ms`, `sleep_ms` |
| [`auxid.env`](src/ixx/auxid-env.ixx) | Environment variables, `arguments`, `executable_path`, standard directories |
| [`auxid.io`](src/ixx/auxid-io.ixx) | Standard input and output: `print`, `print_error`, `flush`, `read_line`, `read_all`, and `use_bytes` for input or output that is not text |
| [`auxid.ipc`](src/ixx/auxid-ipc.ixx) | Pipes, `Channel`, `ChannelListener`, `InstanceLock` |
| [`auxid.proc`](src/ixx/auxid-proc.ixx) | `spawn`, `Process`, and `LifetimeGroup`, which ends child processes when it closes |
| [`auxid.dl`](src/ixx/auxid-dl.ixx) | `Library`: open, look up a symbol, close |
| [`auxid.test`](src/ixx/auxid-test.ixx) | A small test framework, which Auxid uses itself. With the environment variable `AUXID_TEST=HashMap,string::find`, only tests with one of these in their name run |

Interfaces are in `src/ixx`, implementations in `src/cpp`, and the public headers (`api.hpp`, `macros.hpp`, `validator.hpp`, `freestanding.hpp` and `format.hpp`) in `include/auxid`. rpmalloc and wyhash are vendored under `src/c/vendor` and `src/h/vendor`, and {fmt} under `include/auxid/vendor`.

## Without an operating system: libauxid-core

The build makes two libraries from the same sources:

- **`libauxid`** is everything above.
- **`libauxid-core`** is `auxid.core`, `auxid.memory` and `auxid.containers` with nothing underneath: no operating system and no C++ runtime library. It is for kernels, drivers, bootloaders and bare metal. The environment provides five hooks (heap, panic, a random seed) and the C string functions, and `import auxid;` gives the three modules.

Strings, `Result`, `Option`, the hash containers, `CompactVec`, `SlotMap`, arenas and the smart pointers all work there. `String::format` (on the vendored {fmt}) and `Vec` (a `CompactVec`) work too. `Mutex` and the OS modules don't. Pass `-DAuxid_BUILD_HOSTED=OFF` to build only `libauxid-core`, for example from a kernel toolchain. The contract, including what the environment provides, is in [docs/FREESTANDING.md](docs/FREESTANDING.md). For the kernel's own code, two plain headers have locks, device registers, pointers from user mode and a checked reader for bytes: [docs/KERNEL.md](docs/KERNEL.md).

A program links one of the two libraries, not both.

## Related

[auxid-cli](https://github.com/auxid-org/auxid-cli) has the `auxid` command: `auxid new` makes a new project with everything set up, and `auxid validate` checks its code.

## Building and testing

```bash
cmake --preset x64-linux
cmake --build --preset x64-linux --config Release
ctest --preset x64-linux --output-on-failure
```

These are the main presets. [CMakePresets.json](CMakePresets.json) also has shared-library, sanitizer and benchmark ones.

The x64 presets of Auxid build for processors with AVX2 and FMA (2013 and later), and a program with those flags crashes on older ones. A project that has to run there sets its own flags instead of using the files in `cmake/toolchains`.

`-DAUXID_SANITIZER=` takes `ASAN`, `UBSAN`, `TSAN`, `MSAN` or `FUZZER`. The last one is for libFuzzer, together with AddressSanitizer: link the program that has `LLVMFuzzerTestOneInput` with `-fsanitize=fuzzer`. To use several processor cores, start several of them on one folder of inputs with `-reload=5`. libFuzzer's own mode for that, `-fork`, crashed by itself with Clang 23.

| Target | Presets |
| --- | --- |
| Linux x64 | `x64-linux` |
| Linux ARM64 | `arm64-linux` (cross), `arm64-linux-native` |
| macOS | `arm64-darwin`, `x64-darwin` (Homebrew LLVM: `brew install llvm ninja`) |
| Windows x64 | `x64-windows-clang` |
| Windows ARM64 | `arm64-windows-clang` (cross) |
| WebAssembly | `wasm32-emscripten` (uses the system malloc instead of rpmalloc) |

[CI](.github/workflows/ci.yaml) runs on every push and pull request to `main`. It covers Linux x64, Windows Clang (static and shared) and WebAssembly, plus ASan, UBSan and TSan on Linux. macOS ARM64 is tested by hand before a release. The Linux builds run with Clang 21 and 23, and the static Windows ones with Clang 22 and the newest, at C++20 and C++23.

WebAssembly builds use pthreads by default, so pages that load them must be cross-origin isolated (send `Cross-Origin-Opener-Policy: same-origin` and `Cross-Origin-Embedder-Policy: require-corp`). Pass `-DAUXID_WASM_THREADS=OFF` for a single-threaded build that any page can load; `Thread::create` then returns an error. The `-pthread` flag is attached to the `libauxid` target, so libraries that link it get the matching setting and shouldn't add `-pthread` themselves. CI builds and tests both modes.

The library is static unless you pass `-DAuxid_BUILD_SHARED=ON`. CI tests the shared build on Windows only. On Linux the test suite doesn't link against it yet, and WebAssembly doesn't support it.

The C++ standard library's own checks are on in `libauxid` and in every target that links it: with libc++ and libstdc++, an index out of range or `*` on an empty `std::optional` stops the program instead of being undefined behavior. Pass `-DAUXID_STDLIB_HARDENING=OFF` to turn them off. `libauxid-core` and Microsoft's library aren't covered.

Arithmetic that C++ leaves undefined, such as signed overflow and division by zero, stops the program in the same targets, and the compiler may not remove a loop that never ends (`-fno-finite-loops`). On Linux, a function with large variables also stops at the end of the stack instead of skipping its guard page (`-fstack-clash-protection`). On macOS, where Clang can't do that, the compiler refuses a function whose frame is larger than that page (`-Wframe-larger-than=16384`, as an error), so keep large buffers in a `Vec`. Sanitizer builds don't have that limit. `-DAUXID_CHECKED_ARITHMETIC=OFF` turns all of these off.

After changing code, commit it and run `python3 tools/authorship_map.py` to update the [AI-Human Map](AI-Human-Map.md). CI checks that it is up to date.

## Dependencies

The vendored [rpmalloc](https://github.com/mjansson/rpmalloc) and [wyhash](https://github.com/wangyi-fudan/wyhash) keep their own licenses, recorded in their source headers. The vendored [{fmt}](https://github.com/fmtlib/fmt), which Auxid formats with, keeps its MIT license, in `include/auxid/vendor/fmt/LICENSE`.

## License

Copyright © 2026 IASoft (PVT) LTD. Licensed under either of, at your option:

- the [Apache License, Version 2.0](LICENSE-APACHE)
- the [MIT License](LICENSE-MIT)

Unless you explicitly state otherwise, any contribution you submit for inclusion in Auxid is licensed as above, without any additional terms or conditions.
