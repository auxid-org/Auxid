# Auxid: The Rigid C++ Platform.
#
# Copyright (C) 2026 I-A-S (ias@iasoft.dev)
# Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
#
# SPDX-License-Identifier: Apache-2.0 OR MIT
# This source code is licensed under the Apache License, Version 2.0, or the MIT License, at your option.
# Copies of both licenses are in the LICENSE-APACHE and LICENSE-MIT files at the root of this project.

# Fails if a libauxid-core source includes a header outside the freestanding list in
# docs/FREESTANDING.md. Each source is preprocessed as libauxid-core builds it
# (AUXID_FREESTANDING=1), and the compiler's -H output gives the headers it includes, after
# #if: a hosted header behind #if !AUXID_FREESTANDING is not reported. The check covers every
# include made by Auxid's own files and by the vendored {fmt}, at any depth; what a standard
# header includes in turn is the standard library's business.
#
#   -DAUXID_CXX=<clang++ or g++>
#   -DAUXID_FLAGS=<a|b|...>   -std, -D and target flags, separated by '|'
#   -DAUXID_ROOT=<repository root>

cmake_minimum_required(VERSION 3.28)

foreach(_var AUXID_CXX AUXID_FLAGS AUXID_ROOT)
    if(NOT DEFINED ${_var})
        message(FATAL_ERROR "auxid_lint_freestanding_headers: ${_var} not set.")
    endif()
endforeach()

string(REPLACE "|" ";" _flags "${AUXID_FLAGS}")

# Preprocessor output is thrown away, but not into /dev/null, which Windows lacks.
set(_scratch "${CMAKE_CURRENT_BINARY_DIR}/auxid_lint_freestanding_headers")
file(MAKE_DIRECTORY "${_scratch}")
file(WRITE "${_scratch}/empty.cpp" "")

# Clang leaves a header out of -H once an earlier include has pulled it in, which would hide
# a hosted header that an allowed one happens to include. -fshow-skipped-includes lists it
# anyway. GCC has no such flag, so there the check covers first inclusions only.
execute_process(
    COMMAND "${AUXID_CXX}" -x c++ -fshow-skipped-includes -E -o "${_scratch}/probe.i" "${_scratch}/empty.cpp"
    RESULT_VARIABLE _rc
    OUTPUT_QUIET ERROR_QUIET
)
if(_rc EQUAL 0)
    list(APPEND _flags -fshow-skipped-includes)
endif()

# The libauxid-core sources, and the public headers a kernel includes.
set(_sources
    "${AUXID_ROOT}/src/ixx/auxid.ixx"
    "${AUXID_ROOT}/src/ixx/auxid-core.ixx"
    "${AUXID_ROOT}/src/ixx/auxid-memory.ixx"
    "${AUXID_ROOT}/src/ixx/auxid-containers.ixx"
    "${AUXID_ROOT}/src/cpp/auxid-core.cpp"
    "${AUXID_ROOT}/src/cpp/auxid-containers.cpp"
    "${AUXID_ROOT}/src/cpp/auxid-fmt.cpp"
    "${AUXID_ROOT}/include/auxid/format.hpp"
    "${AUXID_ROOT}/include/auxid/api.hpp"
    "${AUXID_ROOT}/include/auxid/macros.hpp"
    "${AUXID_ROOT}/include/auxid/validator.hpp"
    "${AUXID_ROOT}/include/auxid/freestanding.hpp"
)

# Keep in step with docs/FREESTANDING.md.
set(_allowed
    # Auxid's own and vendored headers.
    api.hpp macros.hpp validator.hpp freestanding.hpp format.hpp wyhash.h base.h format.h format-inl.h
    # C++ headers that are freestanding as of C++26. Auxid uses only header-only parts.
    algorithm atomic bit compare concepts cstddef cstdint expected functional initializer_list
    iterator limits memory new optional ranges source_location span string_view tuple
    type_traits utility version
    # C headers: the freestanding ones, and <string.h> for the string functions.
    float.h limits.h stddef.h stdint.h string.h
    # Compiler intrinsics and target macros.
    emmintrin.h arm_neon.h wasm_simd128.h intrin.h TargetConditionals.h
)

set(_violations "")
foreach(_src IN LISTS _sources)
    execute_process(
        COMMAND "${AUXID_CXX}" -x c++ ${_flags}
                "-I${AUXID_ROOT}/include" "-I${AUXID_ROOT}/src/h/vendor" "-I${AUXID_ROOT}/src/hpp"
                -E -H -o "${_scratch}/out.i" "${_src}"
        OUTPUT_VARIABLE _out
        ERROR_VARIABLE _err
        RESULT_VARIABLE _rc
    )
    if(NOT _rc EQUAL 0)
        message(FATAL_ERROR "auxid_lint_freestanding_headers: preprocessing '${_src}' failed:\n${_err}")
    endif()
    string(REPLACE "\n" ";" _lines "${_err}")
    # -H prints one dot per include depth. _includers holds, per depth, whether the file at that
    # depth is one whose includes are checked: the source itself, then Auxid's and fmt's headers.
    set(_includers "1")
    foreach(_line IN LISTS _lines)
        if(NOT _line MATCHES "^(\\.+) (.+)$")
            continue()
        endif()
        string(LENGTH "${CMAKE_MATCH_1}" _depth)
        set(_path "${CMAKE_MATCH_2}")
        get_filename_component(_name "${_path}" NAME)
        # Apple Clang-based drivers also list the SDK's SDKSettings.json, which is no header.
        if(_name MATCHES "\\.json$")
            continue()
        endif()
        math(EXPR _parent "${_depth} - 1")
        list(SUBLIST _includers 0 ${_depth} _includers)
        list(GET _includers ${_parent} _parent_checked)
        set(_checked 0)
        if(_parent_checked)
            if(NOT _name IN_LIST _allowed)
                list(APPEND _violations "${_src}: includes <${_name}>")
            endif()
            if(_path MATCHES "/(include/auxid|src/hpp)/")
                set(_checked 1)
            endif()
        endif()
        list(APPEND _includers ${_checked})
    endforeach()
endforeach()

if(_violations)
    message("libauxid-core sources include hosted headers:")
    foreach(_v IN LISTS _violations)
        message("  ${_v}")
    endforeach()
    list(LENGTH _violations _n)
    message(FATAL_ERROR "auxid_lint_freestanding_headers: ${_n} violation(s) found.")
endif()

message(STATUS "auxid_lint_freestanding_headers: clean")
