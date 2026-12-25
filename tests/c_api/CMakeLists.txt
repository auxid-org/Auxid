# Auxid: The Rigid C++ Platform.
#
# Copyright (C) 2026 I-A-S (ias@iasoft.dev)
# Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
#
# SPDX-License-Identifier: Apache-2.0 OR MIT
# This source code is licensed under the Apache License, Version 2.0, or the MIT License, at your option.
# Copies of both licenses are in the LICENSE-APACHE and LICENSE-MIT files at the root of this project.


# A small library with a C API, and programs that use it.

auxid_add_c_library(words_c
    NAME words
    PREFIX words_
    VERSION 1.2.3
    SOURCES words.cpp
    INCLUDE_DIR "${CMAKE_CURRENT_LIST_DIR}/include"
    LINK libauxid
)

add_executable(CApi main.c)
target_link_libraries(CApi PRIVATE words_c)
if(WIN32)
    add_custom_command(TARGET CApi POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:words_c> $<TARGET_FILE_DIR:CApi>)
endif()
add_test(NAME CApi COMMAND CApi)
add_test(NAME CApi-panic COMMAND CApi panic)

add_executable(CApiUnload unload.c)
target_include_directories(CApiUnload PRIVATE include)
find_package(Threads REQUIRED)
target_link_libraries(CApiUnload PRIVATE Threads::Threads ${CMAKE_DL_LIBS})
add_dependencies(CApiUnload words_c)
add_test(NAME CApi-unload COMMAND CApiUnload $<TARGET_FILE:words_c>)

if(CMAKE_NM AND NOT WIN32)
    add_test(NAME CApi-exports COMMAND ${CMAKE_COMMAND}
        "-DNM=${CMAKE_NM}" "-DLIBRARY=$<TARGET_FILE:words_c>" "-DDYNAMIC=$<$<PLATFORM_ID:Linux>:-D>"
        -P "${CMAKE_CURRENT_LIST_DIR}/exports.cmake")
endif()
