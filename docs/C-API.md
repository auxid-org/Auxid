# A C API for a library built on Auxid

Only programs built with Clang can `import` a library built on Auxid. A C API opens it to every other compiler and language. The code behind it stays as safe as before. The caller loses the checks on its own side: a C program can still use a handle after it destroyed it.

Auxid has two things for this. Both are used by the small library in [tests/c_api](../tests/c_api).

## The CMake function

```cmake
auxid_add_c_library(words_c
    NAME words                  # words.dll, libwords.so, libwords.dylib, and find_package(words)
    PREFIX words_               # only functions that start with this are exported
    VERSION 1.2.3
    SOURCES src/words_c.cpp
    INCLUDE_DIR "${CMAKE_CURRENT_LIST_DIR}/include"
    LINK words_cpp libauxid
)
```

The shared library has Auxid inside, and on Linux the C++ standard library too. Install it with `cmake --install <build directory> --component words`. A project with any compiler then writes `find_package(words)` and links `words::words`.

- Leave `AUXID_OVERRIDE_MALLOC` off, or the library may replace `malloc` in the program that loads it.
- A block of memory must go back to the side that allocated it. Give every handle a `_destroy` function, and never ask the caller to `free` something.
- On Linux and Windows the library stays in memory after `dlclose` or `FreeLibrary`, because the heap cleans up when a thread ends.
- WebAssembly has no shared libraries. Link the C API statically there.

## The module

`import auxid.capi;` is not part of `import auxid;`.

| Name in `au::capi` | Use |
| --- | --- |
| `make_version`, `is_compatible` | Whether a program built with one header can use this library |
| `read_struct`, `write_struct` | Structs whose first member is `uint32_t struct_size`, so that later versions can add members at the end |
| `make_handle`, `destroy_handle` | A C++ value behind a pointer that C knows only by name |
| `to_c_text`, `to_c_list` | Show text or a list without a copy, as a struct of a pointer and a 32-bit size |
| `to_c`, `SAME_LAYOUT` | Copy plain data into its C twin, such as a vector of three floats |
| `to_count` | A size as 32 bits. One that does not fit stops the program |

The functions that follow a pointer of the caller believe it, so they need trusted code. Keep the C API a thin layer that only checks and converts, and the rest in Strict.

## When something goes wrong

Return a status number for errors. `au::Status` has the numbers, and they mean the same in every package, so take them over with the same values: `WORDS_STATUS_NOT_FOUND` is 10. `error.status()` gives the number for every `au::Error`, also for one that came from the file system. In the C++ code, `return fail(Status::NotFound, "there is no word '{}'", word);` makes such an error.

New numbers can be added, so callers must accept ones that they do not know. 1 to 99 are for everybody. A package that needs its own takes a block of 100 from this list, and adds itself here:

| Numbers | Package |
| --- | --- |
| 100 to 199 | Impaws |
| 200 to 299 | LogicBlocks |

 A panic, which is a bug, ends the whole program that loaded the library. `au::set_panic_hook` gives the caller the message first, for example for a log. Offer it as a function of your API. The hook is not called when undefined arithmetic stops the program with a trap.
