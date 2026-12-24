# Auxid: The Rigid C++ Platform.
#
# Copyright (C) 2026 I-A-S (ias@iasoft.dev)
# Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
#
# SPDX-License-Identifier: Apache-2.0 OR MIT
# This source code is licensed under the Apache License, Version 2.0, or the MIT License, at your option.
# Copies of both licenses are in the LICENSE-APACHE and LICENSE-MIT files at the root of this project.

# Three checks that libauxid-core stays freestanding:
#   FreestandingSmoke    runs smoke.cpp on hooks built on the host C library.
#   FreestandingSymbols  smoke.cpp and libauxid-core together need no symbol beyond the hooks,
#                        the C string functions and compiler builtins.
#   FreestandingHeaders  the freestanding sources include only freestanding headers.

add_library(auxid_core_smoke_obj OBJECT smoke.cpp)
target_link_libraries(auxid_core_smoke_obj PRIVATE libauxid-core)
set_target_properties(auxid_core_smoke_obj PROPERTIES CXX_SCAN_FOR_MODULES ON)

add_executable(FreestandingSmoke runner.c $<TARGET_OBJECTS:auxid_core_smoke_obj>)
target_link_libraries(FreestandingSmoke PRIVATE libauxid-core)
if(EMSCRIPTEN)
    # The smoke test has no threads, and libauxid-core is built without -pthread, so the
    # pthread link options the top-level CMakeLists.txt sets for every target don't apply.
    get_target_property(_auxid_smoke_link FreestandingSmoke LINK_OPTIONS)
    if(_auxid_smoke_link)
        list(FILTER _auxid_smoke_link EXCLUDE REGEX "^-s(PROXY_TO_PTHREAD|PTHREAD_POOL_SIZE)")
        set_target_properties(FreestandingSmoke PROPERTIES LINK_OPTIONS "${_auxid_smoke_link}")
    endif()
endif()
add_test(NAME FreestandingSmoke COMMAND FreestandingSmoke)

if(MSVC)
    # The symbol and header checks read nm and -H output. clang-cl builds still compile
    # libauxid-core and run the smoke test.
    return()
endif()

if(NOT AUXID_SANITIZER OR AUXID_SANITIZER STREQUAL "OFF")
    if(CMAKE_NM)
        if(CMAKE_SYSTEM_NAME STREQUAL "Darwin")
            set(_auxid_strip_underscore ON)
        else()
            set(_auxid_strip_underscore OFF)
        endif()
        # A system objdump cannot read WebAssembly, which has no sections to look for.
        set(_auxid_objdump "")
        if(CMAKE_OBJDUMP AND NOT EMSCRIPTEN)
            # Without optimization, Clang keeps an initializer for every module on macOS, also if it does nothing.
            if(APPLE)
                set(_auxid_objdump "$<$<NOT:$<CONFIG:Debug>>:${CMAKE_OBJDUMP}>")
            else()
                set(_auxid_objdump "${CMAKE_OBJDUMP}")
            endif()
        endif()
        add_test(
            NAME FreestandingSymbols
            COMMAND ${CMAKE_COMMAND}
                    "-DAUXID_NM=${CMAKE_NM}"
                    "-DAUXID_OBJDUMP=${_auxid_objdump}"
                    "-DAUXID_OBJECTS=$<JOIN:$<TARGET_OBJECTS:auxid_core_smoke_obj>,|>|$<TARGET_FILE:libauxid-core>"
                    "-DAUXID_STRIP_UNDERSCORE=${_auxid_strip_underscore}"
                    -P "${AUXID_ROOT}/cmake/auxid_check_freestanding_symbols.cmake"
        )
    else()
        message(STATUS "Auxid: no nm found; FreestandingSymbols is skipped")
    endif()
endif()

if(CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "GNU" OR
   (NOT CMAKE_CXX_COMPILER_FRONTEND_VARIANT AND CMAKE_CXX_COMPILER_ID MATCHES "^(Clang|GNU)$"))
    get_directory_property(_auxid_defs DIRECTORY "${AUXID_ROOT}" COMPILE_DEFINITIONS)
    set(_auxid_flags "-std=c++${CMAKE_CXX_STANDARD}" "-ffreestanding" "-DAUXID_FREESTANDING=1")
    foreach(_def IN LISTS _auxid_defs)
        list(APPEND _auxid_flags "-D${_def}")
    endforeach()
    if(CMAKE_OSX_SYSROOT)
        list(APPEND _auxid_flags "-isysroot" "${CMAKE_OSX_SYSROOT}")
    endif()
    if(CMAKE_CXX_COMPILER_TARGET)
        list(APPEND _auxid_flags "--target=${CMAKE_CXX_COMPILER_TARGET}")
    endif()
    string(JOIN "|" _auxid_flags_joined ${_auxid_flags})
    add_test(
        NAME FreestandingHeaders
        COMMAND ${CMAKE_COMMAND}
                "-DAUXID_CXX=${CMAKE_CXX_COMPILER}"
                "-DAUXID_FLAGS=${_auxid_flags_joined}"
                "-DAUXID_ROOT=${AUXID_ROOT}"
                -P "${AUXID_ROOT}/cmake/auxid_lint_freestanding_headers.cmake"
    )
endif()
