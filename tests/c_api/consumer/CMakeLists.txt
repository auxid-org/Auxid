# Auxid: The Rigid C++ Platform.
#
# Copyright (C) 2026 I-A-S (ias@iasoft.dev)
# Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
#
# SPDX-License-Identifier: Apache-2.0 OR MIT
# This source code is licensed under the Apache License, Version 2.0, or the MIT License, at your option.
# Copies of both licenses are in the LICENSE-APACHE and LICENSE-MIT files at the root of this project.


# A project of its own, which finds the installed library like any other user would. CI builds it with cl and GCC.

cmake_minimum_required(VERSION 3.28)

project(words-consumer C CXX)
enable_testing()

find_package(words 1.2 REQUIRED)

# The same program as C and as C++.
configure_file(../main.c "${CMAKE_CURRENT_BINARY_DIR}/main_cpp.cpp" COPYONLY)
add_executable(ConsumerC ../main.c)
add_executable(ConsumerCpp "${CMAKE_CURRENT_BINARY_DIR}/main_cpp.cpp")

foreach(program IN ITEMS ConsumerC ConsumerCpp)
    target_link_libraries(${program} PRIVATE words::words)
    if(WIN32)
        add_custom_command(TARGET ${program} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:words::words> $<TARGET_FILE_DIR:${program}>)
    endif()
    add_test(NAME ${program} COMMAND ${program})
    add_test(NAME ${program}-panic COMMAND ${program} panic)
endforeach()
