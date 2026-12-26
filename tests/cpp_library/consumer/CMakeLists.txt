# Auxid: The Rigid C++ Platform.
#
# Copyright (C) 2026 I-A-S (ias@iasoft.dev)
# Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
#
# SPDX-License-Identifier: Apache-2.0 OR MIT
# This source code is licensed under the Apache License, Version 2.0, or the MIT License, at your option.
# Copies of both licenses are in the LICENSE-APACHE and LICENSE-MIT files at the root of this project.



# A project of its own, which finds the installed library like any other user would.

cmake_minimum_required(VERSION 3.28)

project(phrases-consumer CXX)
enable_testing()

find_package(phrases 0.3 REQUIRED)

add_executable(Consumer main.cpp)
target_link_libraries(Consumer PRIVATE phrases::phrases)
add_test(NAME Consumer COMMAND Consumer)
