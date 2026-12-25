# Auxid: The Rigid C++ Platform.
#
# Copyright (C) 2026 I-A-S (ias@iasoft.dev)
# Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
#
# SPDX-License-Identifier: Apache-2.0 OR MIT
# This source code is licensed under the Apache License, Version 2.0, or the MIT License, at your option.
# Copies of both licenses are in the LICENSE-APACHE and LICENSE-MIT files at the root of this project.

macro(auxid_setup_project)

    if(NOT CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
        if(CMAKE_CXX_COMPILER_ID STREQUAL "AppleClang")
            message(FATAL_ERROR
                "Auxid does not support AppleClang, because CMake can't build C++ modules with it. "
                "On macOS, install LLVM Clang via Homebrew (brew install llvm) and use the arm64-darwin preset.")
        elseif(CMAKE_CXX_COMPILER_ID STREQUAL "MSVC")
            message(FATAL_ERROR
                "Auxid does not support Microsoft's compiler (cl). Use Clang, which builds for the same ABI and "
                "libraries: the x64-windows-clang preset, or -DCMAKE_C_COMPILER=clang-cl -DCMAKE_CXX_COMPILER=clang-cl "
                "with the Ninja generator.")
        endif()
        message(FATAL_ERROR "Auxid requires Clang or Clang-CL 21 or newer. Current compiler detected: ${CMAKE_CXX_COMPILER_ID}")
    endif()
    if(CMAKE_CXX_COMPILER_VERSION VERSION_LESS 21)
        message(FATAL_ERROR
            "Auxid requires Clang 21 or newer. This is Clang ${CMAKE_CXX_COMPILER_VERSION}: ${CMAKE_CXX_COMPILER}. "
            "Choose another with -DCMAKE_C_COMPILER=... and -DCMAKE_CXX_COMPILER=..., in a new build directory. "
            "Ubuntu and Debian have it from apt.llvm.org, macOS from Homebrew (brew install llvm).")
    endif()

    # C++20 is the minimum; a project that sets a newer standard keeps it. Module
    # interfaces are compiled once, so libauxid and everything importing it must
    # agree: set CMAKE_CXX_STANDARD before adding Auxid.
    if(NOT CMAKE_CXX_STANDARD OR CMAKE_CXX_STANDARD MATCHES "^(98|11|14|17)$")
        set(CMAKE_CXX_STANDARD 20)
    endif()
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
    set(CMAKE_CXX_EXTENSIONS OFF)

    set(CMAKE_CXX_SCAN_FOR_MODULES OFF)
    set(CMAKE_C_STANDARD 11)
    set(CMAKE_C_STANDARD_REQUIRED ON)
    set(CMAKE_C_EXTENSIONS OFF)
    set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
    set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")
    set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")

    if(WIN32)
        add_compile_definitions(NOMINMAX)
    endif()

    if(EMSCRIPTEN OR CMAKE_SYSTEM_PROCESSOR MATCHES "wasm32|emscripten")
        set(AUXID_ARCH_WASM TRUE CACHE INTERNAL "")
        add_compile_definitions(AUXID_ARCH_WASM=1)
    elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "amd64|x86_64|AMD64")
        set(AUXID_ARCH_X64 TRUE CACHE INTERNAL "")
        add_compile_definitions(AUXID_ARCH_X64=1)
    elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "aarch64|arm64|ARM64")
        set(AUXID_ARCH_ARM64 TRUE CACHE INTERNAL "")
        add_compile_definitions(AUXID_ARCH_ARM64=1)
    else()
        message(WARNING "Auxid: Unrecognized architecture '${CMAKE_SYSTEM_PROCESSOR}'. Proceed with caution.")
    endif()

    if(AUXID_ARCH_X64)
        add_compile_definitions(AUXID_HAS_SSE2=1)
    endif()
    if(AUXID_ARCH_ARM64)
        add_compile_definitions(AUXID_HAS_NEON=1)
    endif()
    if(AUXID_ARCH_WASM)
        add_compile_definitions(AUXID_HAS_WASM_SIMD128=1)
    endif()

    option(AUXID_DISABLE_HASHMAP_SIMD "Force the scalar SwissTable probe path" OFF)
    if(AUXID_DISABLE_HASHMAP_SIMD)
        add_compile_definitions(AUXID_DISABLE_HASHMAP_SIMD=1)
    endif()

    if(EMSCRIPTEN OR AUXID_ARCH_WASM)
        set(AUXID_USE_SYSTEM_MALLOC TRUE CACHE INTERNAL "")
        message(STATUS "Auxid: WASM/Emscripten target detected - using system malloc instead of rpmalloc.")
    endif()

    # emscan-deps (the C++ module dependency scanner) runs clang-scan-deps with
    # em++ as argv[0], so clang derives its resource dir from em++'s location and
    # misses the builtin headers (wasm_simd128.h, stddef.h, ...). Pin it explicitly.
    if(EMSCRIPTEN)
        execute_process(
            COMMAND "${CMAKE_CXX_COMPILER}" -print-resource-dir
            OUTPUT_VARIABLE AUXID_EMSCRIPTEN_RESOURCE_DIR
            OUTPUT_STRIP_TRAILING_WHITESPACE
            RESULT_VARIABLE _auxid_resdir_result)
        if(_auxid_resdir_result EQUAL 0 AND IS_DIRECTORY "${AUXID_EMSCRIPTEN_RESOURCE_DIR}")
            add_compile_options("-resource-dir=${AUXID_EMSCRIPTEN_RESOURCE_DIR}")
        else()
            message(WARNING "Auxid: Could not query the Emscripten clang resource dir; module dependency scanning may fail to find builtin headers.")
        endif()
    endif()

    # A freestanding-only build (Auxid_BUILD_HOSTED=OFF) has no threads library.
    if((NOT DEFINED Auxid_BUILD_HOSTED OR Auxid_BUILD_HOSTED)
       AND (CMAKE_SYSTEM_NAME STREQUAL "Linux" OR CMAKE_SYSTEM_NAME STREQUAL "Darwin"))
        set(THREADS_PREFER_PTHREAD_FLAG ON)
        find_package(Threads REQUIRED)
        add_compile_options(-pthread)
        add_link_options(-pthread)
    endif()

    include(${AUXID_ROOT}/cmake/auxid_sanitizers.cmake)
    auxid_apply_sanitizers()

endmacro()