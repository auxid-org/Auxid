# Auxid: The Rigid C++ Platform.
#
# Copyright (C) 2026 I-A-S (ias@iasoft.dev)
# Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
#
# SPDX-License-Identifier: Apache-2.0 OR MIT
# This source code is licensed under the Apache License, Version 2.0, or the MIT License, at your option.
# Copies of both licenses are in the LICENSE-APACHE and LICENSE-MIT files at the root of this project.

# Fails if the given objects and archives, taken together, need a symbol a freestanding
# environment does not promise: anything but the auxid_* hooks, the C string functions in
# docs/FREESTANDING.md and the compiler's own support routines. A call into the C++
# runtime (operator new, __cxa_guard_acquire, __cxa_atexit, TLS) or the C library shows
# up here.
#
# Constructors of globals and thread-local variables can leave only a section behind, and no
# symbol. With AUXID_OBJDUMP, those sections are refused too (ELF and Mach-O; WebAssembly has no such sections).
#
#   -DAUXID_NM=<nm>                  nm or llvm-nm
#   -DAUXID_OBJDUMP=<objdump>        optional, objdump or llvm-objdump
#   -DAUXID_OBJECTS=<a|b|...>        objects and archives, separated by '|'
#   -DAUXID_STRIP_UNDERSCORE=ON|OFF  Mach-O prefixes every C symbol with '_'

cmake_minimum_required(VERSION 3.28)

foreach(_var AUXID_NM AUXID_OBJECTS)
    if(NOT DEFINED ${_var})
        message(FATAL_ERROR "auxid_check_freestanding_symbols: ${_var} not set.")
    endif()
endforeach()

string(REPLACE "|" ";" _inputs "${AUXID_OBJECTS}")

set(_allowed
    # Hooks: <auxid/freestanding.hpp>.
    auxid_heap_alloc auxid_heap_realloc auxid_heap_free auxid_panic auxid_random_seed
    # The C string functions the environment provides.
    memcpy memmove memset memcmp memchr strlen
)

# Compiler support the environment links anyway (compiler-rt builtins or libgcc, stack
# protector and stack probes, and the Mach-O/ELF linker symbols).
set(_allowed_patterns
    "^__(u?(div|mod|mul)[sdt]i3|u?divmod[sdt]i4)$"
    "^__(ashl|ashr|lshr)[dt]i3$"
    # Software floating point, for a long double the hardware lacks (128-bit on WebAssembly and
    # AArch64); {fmt} formats long double.
    "^__(add|sub|mul|div|neg|cmp|eq|ne|lt|le|gt|ge|unord|pow)[sdtx]f[23]$"
    "^__(extend|trunc)[hsdtx]f[hsdtx]f2$"
    "^__(fix|fixuns)[sdtx]f[sdt]i$"
    "^__float(un)?[sdt]i[sdtx]f$"
    "^__stack_chk_(fail|guard)$"
    "^_?_?chkstk(_darwin)?$"
    "^__bzero$|^bzero$"
    "^_GLOBAL_OFFSET_TABLE_$"
    # Defined by the WebAssembly linker.
    "^__(stack_pointer|indirect_function_table|memory_base|table_base|tls_base)$"
    "^__aarch64_(cas|swp|ldadd|ldclr|ldeor|ldset)[0-9]+_(relax|acq|rel|acq_rel)$"
    # MSVC-ABI compilers reference it from any object that uses floating point; the CRT
    # defines it, and a kernel without the CRT defines it itself (docs/FREESTANDING.md).
    "^_fltused$"
)

set(_defined "")
set(_undefined "")

foreach(_input IN LISTS _inputs)
    if(NOT EXISTS "${_input}")
        message(FATAL_ERROR "auxid_check_freestanding_symbols: '${_input}' does not exist.")
    endif()
    execute_process(
        COMMAND "${AUXID_NM}" -g -P "${_input}"
        OUTPUT_VARIABLE _out
        ERROR_VARIABLE _err
        RESULT_VARIABLE _rc
    )
    if(NOT _rc EQUAL 0)
        message(FATAL_ERROR "auxid_check_freestanding_symbols: ${AUXID_NM} failed on '${_input}':\n${_err}")
    endif()
    string(REPLACE "\n" ";" _lines "${_out}")
    foreach(_line IN LISTS _lines)
        # "name type [value [size]]"; archive member headers ("lib.a[x.o]:") have no type.
        if(NOT _line MATCHES "^([^ ]+) ([A-Za-z])( |$)")
            continue()
        endif()
        set(_name "${CMAKE_MATCH_1}")
        set(_type "${CMAKE_MATCH_2}")
        if(AUXID_STRIP_UNDERSCORE AND _name MATCHES "^_(.*)$")
            set(_name "${CMAKE_MATCH_1}")
        endif()
        if(_type STREQUAL "U")
            list(APPEND _undefined "${_name}")
        elseif(NOT _type MATCHES "^[wv]$")
            # w/v are weak references that may stay unresolved.
            list(APPEND _defined "${_name}")
        endif()
    endforeach()
endforeach()

if(AUXID_OBJDUMP)
    foreach(_input IN LISTS _inputs)
        execute_process(
            COMMAND "${AUXID_OBJDUMP}" -h "${_input}"
            OUTPUT_VARIABLE _out
            ERROR_VARIABLE _err
            RESULT_VARIABLE _rc
        )
        if(NOT _rc EQUAL 0)
            message(FATAL_ERROR "auxid_check_freestanding_symbols: ${AUXID_OBJDUMP} failed on '${_input}':\n${_err}")
        endif()
        string(REGEX MATCHALL
            "[ \t](\\.init_array|\\.fini_array|\\.ctors|\\.dtors|\\.tbss|\\.tdata|__mod_init_func|__init_offsets|__thread_[a-z]+)[^ \t\n]*"
            _sections "${_out}")
        if(_sections)
            list(REMOVE_DUPLICATES _sections)
            message(FATAL_ERROR
                "auxid_check_freestanding_symbols: '${_input}' has a constructor of a global, or a thread-local variable:${_sections}")
        endif()
    endforeach()
endif()

list(REMOVE_DUPLICATES _undefined)
set(_violations "")
foreach(_name IN LISTS _undefined)
    if(_name IN_LIST _defined OR _name IN_LIST _allowed)
        continue()
    endif()
    set(_ok OFF)
    foreach(_pattern IN LISTS _allowed_patterns)
        if(_name MATCHES "${_pattern}")
            set(_ok ON)
            break()
        endif()
    endforeach()
    if(NOT _ok)
        list(APPEND _violations "${_name}")
    endif()
endforeach()

if(_violations)
    message("libauxid-core needs symbols a freestanding environment does not provide:")
    foreach(_v IN LISTS _violations)
        message("  ${_v}")
    endforeach()
    list(LENGTH _violations _n)
    message(FATAL_ERROR "auxid_check_freestanding_symbols: ${_n} unexpected symbol(s).")
endif()

list(LENGTH _undefined _n_undefined)
message(STATUS "auxid_check_freestanding_symbols: clean (${_n_undefined} external references checked)")
