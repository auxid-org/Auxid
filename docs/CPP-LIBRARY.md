# A C++ library that doesn't show Auxid

A library can use Auxid inside and still have a plain C++ header. Programs that use it then need no modules and no Auxid, and can be built with GCC as well as Clang. The example is in [tests/cpp_library](../tests/cpp_library).

```cmake
add_library(phrases STATIC phrases.cpp)
target_link_libraries(phrases PRIVATE libauxid)
target_include_directories(phrases PUBLIC include)
set_target_properties(phrases PROPERTIES CXX_SCAN_FOR_MODULES ON)

auxid_install_cpp_library(phrases
    NAME phrases                # find_package(phrases) and phrases::phrases
    VERSION 0.3.1
    INCLUDE_DIR "${CMAKE_CURRENT_LIST_DIR}/include"
    LIBRARIES phrases-text      # other static libraries of the project that it needs
    SYSTEM ws2_32               # and libraries of the system
)
```

`cmake --install <build directory> --component phrases` installs the library, `libauxid`, the headers and the CMake package. The folder can be moved afterwards.

- The headers include nothing of Auxid and import no module. Take and return standard types, such as `std::string_view`, `std::span` and `std::string`.
- The program needs the same C++ standard library as yours: libc++ or libstdc++. On Windows it also needs the same setting of `/MD` or `/MT`. Auxid's Windows preset uses `/MT`, and CMake's own default is `/MD`.
- `libauxid` is in a folder of its own, next to your library. A program must not link two libraries that contain different versions of Auxid.
- Your flags become a requirement for the user's computer. The toolchain files of Auxid turn AVX2 on for x64, for example.

For every other compiler or language, and where one of these points is a problem, give the library a [C API](C-API.md) instead.
