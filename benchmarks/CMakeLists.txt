# Auxid: The Rigid C++ Platform.
#
# Copyright (C) 2026 I-A-S (ias@iasoft.dev)
# Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
#
# SPDX-License-Identifier: Apache-2.0 OR MIT
# This source code is licensed under the Apache License, Version 2.0, or the MIT License, at your option.
# Copies of both licenses are in the LICENSE-APACHE and LICENSE-MIT files at the root of this project.

set(AUXID_BENCH_NOEXC_SRC
    "cpp/main.cpp"

    "cpp/containers/hash_map_shared.hpp"
    "cpp/containers/hash_map_vs_unordered_map.cpp"
    "cpp/core/result_vs_exceptions_shared.hpp"
    "cpp/core/result_vs_exceptions.cpp"
)

execute_process(
    COMMAND git rev-parse HEAD
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    OUTPUT_VARIABLE AUXID_BENCH_GIT_COMMIT
    OUTPUT_STRIP_TRAILING_WHITESPACE
    ERROR_QUIET
)
if(NOT AUXID_BENCH_GIT_COMMIT)
    set(AUXID_BENCH_GIT_COMMIT "unknown")
endif()
string(SUBSTRING "${AUXID_BENCH_GIT_COMMIT}" 0 7 AUXID_BENCH_COMMIT_SHORT)

add_executable(AuxidBench ${AUXID_BENCH_NOEXC_SRC})
set_target_properties(AuxidBench PROPERTIES CXX_SCAN_FOR_MODULES ON)
target_compile_definitions(AuxidBench PRIVATE
    AUXID_BENCH_COMMIT="${AUXID_BENCH_COMMIT_SHORT}"
)

add_library(auxid_bench_throw_baseline OBJECT
    "cpp/core/exception_baseline.cpp"
)
set_target_properties(auxid_bench_throw_baseline PROPERTIES
    CXX_SCAN_FOR_MODULES OFF
)
target_link_libraries(auxid_bench_throw_baseline PRIVATE benchmark::benchmark)

if(MSVC)
    target_compile_options(auxid_bench_throw_baseline PRIVATE /EHsc)
else()
    target_compile_options(auxid_bench_throw_baseline PRIVATE -fexceptions)
endif()

target_link_libraries(AuxidBench
    PRIVATE
        libauxid
        benchmark::benchmark
        auxid_bench_throw_baseline
)

if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(AuxidBench PRIVATE
        -Wno-deprecated-declarations
    )
endif()

get_target_property(_auxid_bench_compile_options AuxidBench COMPILE_OPTIONS)
if(_auxid_bench_compile_options)
    target_compile_options(auxid_bench_throw_baseline PRIVATE ${_auxid_bench_compile_options})
endif()
