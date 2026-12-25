# Two libraries from one set of sources:
#
#   libauxid-core  the freestanding subset: auxid.core, auxid.memory and auxid.containers
#                  built with AUXID_FREESTANDING=1. No OS, no C++ runtime library; the
#                  environment provides the hooks in <auxid/freestanding.hpp>. For kernels
#                  and bare metal. Always static. docs/FREESTANDING.md is the contract.
#   libauxid       today's Auxid: the same three modules built hosted, plus the OS layer.
#
# The two define the same module names, so a program links one or the other, never both.

# CMake sets MSVC for clang-cl, which takes the same options as cl. cl itself is not supported.
if(MSVC)
    set(AUXID_CXX_FLAGS_NO_EXCEPTIONS "/EHs-c-")
    set(AUXID_CXX_FLAGS_NO_RTTI "/GR-")
else()
    set(AUXID_CXX_FLAGS_NO_EXCEPTIONS "-fno-exceptions")
    set(AUXID_CXX_FLAGS_NO_RTTI "-fno-rtti")
endif()

set(AUXID_CXX_FLAGS_INTERNAL "${AUXID_CXX_FLAGS_NO_EXCEPTIONS};${AUXID_CXX_FLAGS_NO_RTTI}" CACHE INTERNAL "Auxid compiler flags")
set(AUXID_LINK_FLAGS_INTERNAL "" CACHE INTERNAL "Auxid linker flags")

if(MSVC)
    foreach(_cfg CMAKE_CXX_FLAGS CMAKE_CXX_FLAGS_DEBUG CMAKE_CXX_FLAGS_RELEASE CMAKE_CXX_FLAGS_RELWITHDEBINFO CMAKE_CXX_FLAGS_MINSIZEREL)
        if(DEFINED ${_cfg})
            string(REPLACE "/EHsc" "" ${_cfg} "${${_cfg}}")
            string(REGEX REPLACE "/GR( |$)" " " ${_cfg} "${${_cfg}}")
        endif()
    endforeach()
endif()

include(GNUInstallDirs)

# PUBLIC because a module's importers must be compiled the way the module was.
function(_auxid_check_arithmetic target)
    if(AUXID_CHECKED_ARITHMETIC)
        set(kinds "signed-integer-overflow,integer-divide-by-zero,shift-exponent,float-cast-overflow,array-bounds")
        target_compile_options(${target} PUBLIC
            "$<$<COMPILE_LANGUAGE:CXX>:-fsanitize=${kinds}>"
            "$<$<COMPILE_LANGUAGE:CXX>:-fsanitize-trap=${kinds}>"
        )
        # Otherwise the compiler may remove a loop that never ends, and the code after it.
        if(CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
            set(loops "/clang:-fno-finite-loops")
        else()
            set(loops "-fno-finite-loops")
        endif()
        target_compile_options(${target} PUBLIC "$<$<COMPILE_LANGUAGE:CXX>:${loops}>")
        # A large frame must not skip the guard page at the end of the stack. Clang only knows this for Linux.
        if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
            target_compile_options(${target} PUBLIC "$<$<COMPILE_LANGUAGE:CXX>:-fstack-clash-protection>")
        # On macOS the compiler refuses a larger frame instead. Sanitizers make frames larger.
        elseif(APPLE AND (NOT AUXID_SANITIZER OR AUXID_SANITIZER STREQUAL "OFF"))
            set(page 16384)
            if("${CMAKE_OSX_ARCHITECTURES};${CMAKE_SYSTEM_PROCESSOR}" MATCHES "^x86_64|^;x86_64")
                set(page 4096)
            endif()
            target_compile_options(${target} PUBLIC
                "$<$<COMPILE_LANGUAGE:CXX>:-Wframe-larger-than=${page}>"
                "$<$<COMPILE_LANGUAGE:CXX>:-Werror=frame-larger-than>"
            )
        endif()
    endif()
endfunction()

# Settings both libraries share.
function(_auxid_configure_library target)
    set_target_properties(${target} PROPERTIES CXX_SCAN_FOR_MODULES ON)
    # Importers need C++20 at least, also when they add Auxid without auxid_setup_project().
    target_compile_features(${target} PUBLIC cxx_std_20)

    target_include_directories(${target} PUBLIC
        "$<BUILD_INTERFACE:${AUXID_ROOT}/include>"
        "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>"
    )
    # Importers compile the module interfaces themselves, from the installed copies, so the
    # headers those interfaces include (wyhash and rpmalloc) are installed
    # too, under include/auxid/vendor. auxid_win32.hpp is only used by implementation units.
    target_include_directories(${target} PRIVATE
        "$<BUILD_INTERFACE:${AUXID_ROOT}/src/h/vendor>"
        "$<BUILD_INTERFACE:${AUXID_ROOT}/src/hpp>"
        "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}/auxid/vendor>"
    )

    target_compile_options(${target} PUBLIC ${AUXID_CXX_FLAGS_NO_EXCEPTIONS} $<$<COMPILE_LANGUAGE:CXX>:${AUXID_CXX_FLAGS_NO_RTTI}>)

    # The vendored {fmt} requires UTF-8 string literals with clang-cl (a static_assert in fmt/base.h).
    # PUBLIC because importers compile auxid.containers, which includes fmt, themselves, and
    # code that includes <auxid/format.hpp> includes it too.
    if(MSVC)
        target_compile_options(${target} PUBLIC $<$<COMPILE_LANGUAGE:CXX>:/utf-8>)
    endif()

    target_compile_options(${target} PRIVATE -Wno-TU-local-entity-exposure)
endfunction()

# ---------------------------------------------------------------------------
# libauxid-core
# ---------------------------------------------------------------------------

add_library(libauxid-core STATIC
    cpp/auxid-core.cpp
    cpp/auxid-containers.cpp
    cpp/auxid-fmt.cpp
)

if(NOT WIN32)
    set_target_properties(libauxid-core PROPERTIES OUTPUT_NAME auxid-core)
endif()

target_sources(libauxid-core
    PUBLIC FILE_SET auxid_core_interfaces TYPE CXX_MODULES
        BASE_DIRS "${AUXID_ROOT}/src/ixx"
        FILES
            "${AUXID_ROOT}/src/ixx/auxid.ixx"
            "${AUXID_ROOT}/src/ixx/auxid-core.ixx"
            "${AUXID_ROOT}/src/ixx/auxid-memory.ixx"
            "${AUXID_ROOT}/src/ixx/auxid-containers.ixx"
)

_auxid_configure_library(libauxid-core)

target_compile_definitions(libauxid-core PUBLIC AUXID_FREESTANDING=1)
_auxid_check_arithmetic(libauxid-core)

# libc++'s checks stop with a trap instruction and need no library. libstdc++'s call a function
# that a freestanding program does not have, so they stay off here, also without optimization.
target_compile_definitions(libauxid-core PUBLIC $<$<COMPILE_LANGUAGE:CXX>:_GLIBCXX_NO_ASSERTIONS>)
if(AUXID_STDLIB_HARDENING)
    target_compile_definitions(libauxid-core PUBLIC
        $<$<COMPILE_LANGUAGE:CXX>:_LIBCPP_HARDENING_MODE=_LIBCPP_HARDENING_MODE_FAST>
    )
endif()

# _FORTIFY_SOURCE turns C library calls into __memcpy_chk and the like, which a kernel does
# not provide (glibc toolchains, where libauxid-core is built without -ffreestanding).
if(NOT MSVC)
    target_compile_options(libauxid-core PRIVATE -U_FORTIFY_SOURCE)
endif()


# -ffreestanding is PUBLIC because a module's importers must be compiled the way the module
# was. A kernel adds its own target flags (-mno-red-zone, -mcmodel=kernel, /kernel, ...) on top.
#
# Not where the toolchain ships a std module (e.g. Clang with a hosted libstdc++ 15 or newer): CMake
# may then build that module with each module target's flags, and a hosted std module fails
# under -ffreestanding. CMake finds it through the compiler's modules.json, so this looks
# for the same file. Such a toolchain is a hosted one; a kernel toolchain passes
# -ffreestanding itself, and the FreestandingHeaders and FreestandingSymbols tests hold
# libauxid-core to the freestanding subset either way.
set(_auxid_std_module_json "${CMAKE_CXX_STDLIB_MODULES_JSON}")
if(NOT _auxid_std_module_json AND NOT MSVC)
    foreach(_auxid_json IN ITEMS libstdc++.modules.json libc++.modules.json)
        execute_process(
            COMMAND "${CMAKE_CXX_COMPILER}" ${CMAKE_CXX_COMPILER_ARG1} "-print-file-name=${_auxid_json}"
            OUTPUT_VARIABLE _auxid_json_path
            OUTPUT_STRIP_TRAILING_WHITESPACE
            ERROR_QUIET
            RESULT_VARIABLE _auxid_json_rc
        )
        if(_auxid_json_rc EQUAL 0 AND IS_ABSOLUTE "${_auxid_json_path}" AND EXISTS "${_auxid_json_path}")
            set(_auxid_std_module_json "${_auxid_json_path}")
            break()
        endif()
    endforeach()
endif()
if(NOT MSVC AND NOT _auxid_std_module_json AND NOT CMAKE_CXX_COMPILER_IMPORT_STD)
    target_compile_options(libauxid-core PUBLIC $<$<COMPILE_LANGUAGE:CXX>:-ffreestanding>)
elseif(NOT MSVC)
    message(STATUS "Auxid: the toolchain ships a std module; libauxid-core is built without -ffreestanding")
    # Without -ffreestanding, Clang turns memcmp(...) == 0 into bcmp(), which is not among the
    # C functions the environment provides. -fno-builtin stops that, as -ffreestanding would;
    # -fno-builtin-bcmp would not, because Clang drops it when it compiles a module interface
    # from its .pcm (clang 21). Auxid calls __builtin_memcpy and friends explicitly, so those
    # are still inlined. PUBLIC for the same reason as -ffreestanding.
    target_compile_options(libauxid-core PUBLIC $<$<COMPILE_LANGUAGE:CXX>:-fno-builtin>)
endif()

message(STATUS "Auxid: libauxid-core (freestanding) enabled")

# ---------------------------------------------------------------------------
# libauxid
# ---------------------------------------------------------------------------

if(NOT Auxid_BUILD_HOSTED)
    return()
endif()

set(SRC_FILES cpp/auxid-fmt.cpp)

if(NOT AUXID_USE_SYSTEM_MALLOC)
    list(APPEND SRC_FILES "c/vendor/rpmalloc/rpmalloc.c")
endif()

set(AUXID_IMPL_MODULES
    cpp/auxid-core.cpp
    cpp/auxid-containers.cpp
    cpp/auxid-thread.cpp
    cpp/auxid-time.cpp
    cpp/auxid-env.cpp
    cpp/auxid-fs.cpp
    cpp/auxid-io.cpp
    cpp/auxid-ipc.cpp
    cpp/auxid-proc.cpp
    cpp/auxid-dl.cpp
)

if(Auxid_BUILD_SHARED)
    set(_AUXID_LIB_TYPE SHARED)
else()
    set(_AUXID_LIB_TYPE STATIC)
endif()

add_library(libauxid ${_AUXID_LIB_TYPE} ${SRC_FILES} ${AUXID_IMPL_MODULES})
message(STATUS "Auxid: libauxid library type = ${_AUXID_LIB_TYPE}")

if(NOT WIN32)
    set_target_properties(libauxid PROPERTIES OUTPUT_NAME auxid)
endif()

if(Auxid_BUILD_SHARED)
    target_compile_definitions(libauxid
        PUBLIC  AUXID_SHARED_BUILD=1
        PRIVATE AUXID_BUILDING_LIBRARY=1
    )
    if(WIN32)
        set_target_properties(libauxid PROPERTIES WINDOWS_EXPORT_ALL_SYMBOLS ON)
    else()
        set_target_properties(libauxid PROPERTIES
            CXX_VISIBILITY_PRESET hidden
            C_VISIBILITY_PRESET hidden
            VISIBILITY_INLINES_HIDDEN ON
        )
    endif()
endif()

if(AUXID_USE_SYSTEM_MALLOC)
    target_compile_definitions(libauxid PUBLIC AUXID_USE_SYSTEM_MALLOC=1)
endif()

target_sources(libauxid
    PUBLIC FILE_SET auxid_interfaces TYPE CXX_MODULES
        BASE_DIRS "${AUXID_ROOT}/src/ixx"
        FILES
            "${AUXID_ROOT}/src/ixx/auxid.ixx"
            "${AUXID_ROOT}/src/ixx/auxid-core.ixx"
            "${AUXID_ROOT}/src/ixx/auxid-memory.ixx"
            "${AUXID_ROOT}/src/ixx/auxid-containers.ixx"
            "${AUXID_ROOT}/src/ixx/auxid-thread.ixx"
            "${AUXID_ROOT}/src/ixx/auxid-fs.ixx"
            "${AUXID_ROOT}/src/ixx/auxid-time.ixx"
            "${AUXID_ROOT}/src/ixx/auxid-env.ixx"
            "${AUXID_ROOT}/src/ixx/auxid-io.ixx"
            "${AUXID_ROOT}/src/ixx/auxid-ipc.ixx"
            "${AUXID_ROOT}/src/ixx/auxid-proc.ixx"
            "${AUXID_ROOT}/src/ixx/auxid-dl.ixx"
            "${AUXID_ROOT}/src/ixx/auxid-capi.ixx"
)


_auxid_configure_library(libauxid)
_auxid_check_arithmetic(libauxid)

# PUBLIC because a module's importers must be compiled the way the module was. Each library
# ignores the other's macro.
if(AUXID_STDLIB_HARDENING)
    target_compile_definitions(libauxid PUBLIC
        $<$<COMPILE_LANGUAGE:CXX>:_LIBCPP_HARDENING_MODE=_LIBCPP_HARDENING_MODE_FAST>
        $<$<COMPILE_LANGUAGE:CXX>:_GLIBCXX_ASSERTIONS>
    )
endif()

if(CMAKE_DL_LIBS)
    target_link_libraries(libauxid PRIVATE ${CMAKE_DL_LIBS})
endif()

target_link_options(libauxid    PRIVATE ${AUXID_LINK_FLAGS_INTERNAL})

# auxid.test, the framework Auxid's own tests use. A library of its own, so that it is not
# installed: an exported target must install all of its module interfaces.
add_library(libauxid-test STATIC cpp/auxid-test.cpp)
target_sources(libauxid-test
    PUBLIC FILE_SET auxid_test_interfaces TYPE CXX_MODULES
        BASE_DIRS "${AUXID_ROOT}/src/ixx"
        FILES
            "${AUXID_ROOT}/src/ixx/auxid-test.ixx"
)
set_target_properties(libauxid-test PROPERTIES CXX_SCAN_FOR_MODULES ON)
target_link_libraries(libauxid-test PUBLIC libauxid)
target_include_directories(libauxid-test PRIVATE "${AUXID_ROOT}/src/hpp")
# A shared libauxid makes AUXID_API mean dllimport for its users; here it must mean the
# functions this library defines itself.
target_compile_definitions(libauxid-test PRIVATE AUXID_BUILDING_LIBRARY=1)

target_compile_options(libauxid-test PRIVATE -Wno-TU-local-entity-exposure)

# Auxid's own allocations go through rpmalloc directly (HeapAllocator), with or without the override.
# Never on macOS: there it only catches calls made from the binary that links Auxid, because two-level
# namespaces keep system libraries and frameworks on the system allocator. Memory then crosses between
# the two allocators (strdup, class_copyMethodList, CF and Cocoa objects) and free() crashes.
set(AUXID_RPMALLOC_DEFINITIONS "ENABLE_OVERRIDE=0")
if(AUXID_OVERRIDE_MALLOC)
    if(CMAKE_SYSTEM_NAME STREQUAL "Darwin")
        message(WARNING "AUXID_OVERRIDE_MALLOC does nothing on macOS.")
    else()
        set(AUXID_RPMALLOC_DEFINITIONS "ENABLE_OVERRIDE=1")
    endif()
endif()
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    list(APPEND AUXID_RPMALLOC_DEFINITIONS _DEFAULT_SOURCE _GNU_SOURCE)
endif()
set_source_files_properties(c/vendor/rpmalloc/rpmalloc.c PROPERTIES
        COMPILE_DEFINITIONS "${AUXID_RPMALLOC_DEFINITIONS}"
)

if(CMAKE_SYSTEM_NAME STREQUAL "Linux" OR CMAKE_SYSTEM_NAME STREQUAL "Darwin")
    find_package(Threads REQUIRED)
    target_link_libraries(libauxid PUBLIC Threads::Threads)
endif()

# A module compiled with SIMD cannot be imported by a file compiled without it, so this flag has to
# reach every user too.
if(EMSCRIPTEN)
    foreach(_auxid_library libauxid libauxid-core)
        if(TARGET ${_auxid_library})
            target_compile_options(${_auxid_library} PUBLIC -msimd128)
        endif()
    endforeach()
endif()

# Every object in a WASM link must agree on threads, so -pthread travels with the
# target: libraries that link libauxid pick it up and must not hardcode it.
if(EMSCRIPTEN AND AUXID_WASM_THREADS)
    target_compile_options(libauxid PUBLIC -pthread)
    target_link_options(libauxid PUBLIC -pthread)
endif()
