# Auxid: The Rigid C++ Platform.
#
# Copyright (C) 2026 I-A-S (ias@iasoft.dev)
# Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
#
# SPDX-License-Identifier: Apache-2.0 OR MIT
# This source code is licensed under the Apache License, Version 2.0, or the MIT License, at your option.
# Copies of both licenses are in the LICENSE-APACHE and LICENSE-MIT files at the root of this project.


# A small static library with a plain C++ header, and a program that finds it installed.

add_library(phrases-text STATIC text.cpp)
target_link_libraries(phrases-text PRIVATE libauxid)

add_library(phrases STATIC phrases.cpp)
target_link_libraries(phrases PRIVATE phrases-text libauxid)
target_include_directories(phrases PUBLIC include)

set_target_properties(phrases phrases-text PROPERTIES CXX_SCAN_FOR_MODULES ON)

auxid_install_cpp_library(phrases
    NAME phrases
    VERSION 0.3.1
    INCLUDE_DIR "${CMAKE_CURRENT_LIST_DIR}/include"
    LIBRARIES phrases-text
)

# The flags also say which sanitizer the libraries have.
add_test(NAME CppLibrary-installed COMMAND ${CMAKE_COMMAND}
    "-DBUILD=${CMAKE_BINARY_DIR}" "-DCONFIG=$<CONFIG>" "-DSOURCE=${CMAKE_CURRENT_LIST_DIR}/consumer"
    "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/installed-$<CONFIG>" "-DGENERATOR=${CMAKE_GENERATOR}"
    "-DMAKE=${CMAKE_MAKE_PROGRAM}" "-DC=${CMAKE_C_COMPILER}" "-DCXX=${CMAKE_CXX_COMPILER}"
    "-DFLAGS=${CMAKE_CXX_FLAGS} $<JOIN:$<TARGET_PROPERTY:phrases,LINK_OPTIONS>, >"
    "-DTOOLCHAIN=${CMAKE_TOOLCHAIN_FILE}"
    -P "${CMAKE_CURRENT_LIST_DIR}/installed.cmake")
