# Auxid: The Rigid C++ Platform.
#
# Copyright (C) 2026 I-A-S (ias@iasoft.dev)
# Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
#
# SPDX-License-Identifier: Apache-2.0 OR MIT
# This source code is licensed under the Apache License, Version 2.0, or the MIT License, at your option.
# Copies of both licenses are in the LICENSE-APACHE and LICENSE-MIT files at the root of this project.

cmake_minimum_required(VERSION 3.28)

project(Auxid VERSION 0.15.7 LANGUAGES C CXX)

enable_testing()

set(AUXID_ROOT "${CMAKE_CURRENT_LIST_DIR}" CACHE INTERNAL "")

if(CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
    set(AUXID_IS_TOP_LEVEL ON)
else()
    set(AUXID_IS_TOP_LEVEL OFF)
endif()

# OFF builds only libauxid-core, the freestanding subset, for a kernel or bare-metal
# toolchain that has no OS headers or C++ runtime library (docs/FREESTANDING.md).
option(Auxid_BUILD_HOSTED "Build libauxid, which needs an operating system" ON)

include(cmake/auxid_setup_project.cmake)
include(cmake/auxid_add_c_library.cmake)
include(cmake/auxid_install_cpp_library.cmake)

auxid_setup_project()

option(Auxid_BUILD_TESTS "Build unit tests" ${AUXID_IS_TOP_LEVEL})
option(Auxid_BUILD_BENCHMARKS "Build microbenchmarks (requires Google Benchmark via FetchContent)" OFF)
option(Auxid_BUILD_SHARED "Build libauxid as a shared library" OFF)
# A project that adds Auxid with add_subdirectory or FetchContent and installs a target linking
# it sets this ON before adding Auxid. Auxid then installs its own libraries, interfaces and
# headers, and exports them as Auxid::, so the project's package can find_dependency(Auxid).
option(Auxid_INSTALL "Install Auxid and its CMake package (default: only when Auxid is the top-level project)"
       ${AUXID_IS_TOP_LEVEL})

if(NOT Auxid_BUILD_HOSTED)
    # The tests and benchmarks run on libauxid.
    set(Auxid_BUILD_TESTS OFF)
    set(Auxid_BUILD_BENCHMARKS OFF)
endif()

if(Auxid_BUILD_SHARED AND EMSCRIPTEN)
    message(FATAL_ERROR
        "Auxid_BUILD_SHARED is not supported for Emscripten/WASM targets.")
endif()

# The C++ standard library's own checks stop the program at an index out of range, or at * on
# an empty optional, instead of leaving it undefined. Not for libauxid-core, because a failed
# check may call a function that a freestanding environment does not provide.
option(AUXID_STDLIB_HARDENING "Build libauxid and its users with libc++ or libstdc++ checks turned on" ON)

# C++ leaves signed overflow, division by zero, shifts that are too far and conversions from
# floating point that do not fit undefined. This stops the program there with a trap instruction
# instead, which needs no library.
option(AUXID_CHECKED_ARITHMETIC "Build Auxid and its users so that undefined arithmetic stops the program" ON)

# rpmalloc can also take over malloc, free, new and delete of the whole program that links Auxid. That is a decision
# of the program, so a library built on Auxid must leave this off. macOS and WebAssembly never do it.
option(AUXID_OVERRIDE_MALLOC "Replace malloc, free, new and delete of the whole program with rpmalloc" OFF)

# WebAssembly builds use pthreads by default. Pages loading a threaded build must be
# cross-origin isolated (COOP/COEP headers). Turn this off for single-threaded WASM:
# Thread::spawn then returns an error instead of starting a thread.
option(AUXID_WASM_THREADS "Build WebAssembly targets with pthreads (requires cross-origin isolation)" ON)

if(EMSCRIPTEN)
    add_compile_options(-msimd128)
    add_link_options(
        -sEXIT_RUNTIME=1
        -sALLOW_MEMORY_GROWTH=1
        -sINITIAL_MEMORY=64MB
    )
    if(AUXID_WASM_THREADS)
        # -pthread itself reaches every consumer through the libauxid target (src/CMakeLists.txt).
        add_link_options(
            -sPTHREAD_POOL_SIZE=4
            -sPROXY_TO_PTHREAD
        )
    endif()
endif()

add_subdirectory(src)

if(Auxid_INSTALL)
    include(cmake/auxid_install.cmake)
endif()

if(Auxid_BUILD_TESTS)
  add_subdirectory(tests)

  add_test(
    NAME RigidCppBanList
    COMMAND ${CMAKE_COMMAND}
            -DAUXID_SRC_DIR=${AUXID_ROOT}/src
            -P ${AUXID_ROOT}/cmake/auxid_lint_ban_list.cmake
  )

  add_subdirectory(tests/freestanding)

  # A C API holds a static libauxid.
  if(NOT EMSCRIPTEN AND NOT Auxid_BUILD_SHARED)
    add_subdirectory(tests/c_api)
    add_subdirectory(tests/cpp_library)
  endif()
endif()

if(Auxid_BUILD_BENCHMARKS)
  include(cmake/auxid_fetch_google_benchmark.cmake)
  add_subdirectory(benchmarks)
endif()
