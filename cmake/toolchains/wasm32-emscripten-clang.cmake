# Auxid: The Rigid C++ Platform.
#
# Copyright (C) 2026 I-A-S (ias@iasoft.dev)
# Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
#
# SPDX-License-Identifier: Apache-2.0 OR MIT
# This source code is licensed under the Apache License, Version 2.0, or the MIT License, at your option.
# Copies of both licenses are in the LICENSE-APACHE and LICENSE-MIT files at the root of this project.

# Emscripten has a toolchain file of its own, which also names the scanner that finds the imports of modules. This
# finds it through em++ in PATH, or through EMSDK, so that the presets work without emcmake.
if(NOT EMSCRIPTEN_ROOT_PATH)
    find_program(AUXID_EMXX NAMES em++ em++.bat
        HINTS "$ENV{EMSCRIPTEN}" "$ENV{EMSDK}/upstream/emscripten"
        NO_CMAKE_FIND_ROOT_PATH)
    if(NOT AUXID_EMXX)
        message(FATAL_ERROR
            "Emscripten was not found. Install the Emscripten SDK, and run 'source emsdk_env.sh' in this terminal.")
    endif()
    get_filename_component(AUXID_EMXX "${AUXID_EMXX}" REALPATH)
    get_filename_component(EMSCRIPTEN_ROOT_PATH "${AUXID_EMXX}" DIRECTORY)
    # In Homebrew, em++ is a script next to the folder with the rest.
    if(NOT EXISTS "${EMSCRIPTEN_ROOT_PATH}/cmake" AND EXISTS "${EMSCRIPTEN_ROOT_PATH}/../libexec/cmake")
        get_filename_component(EMSCRIPTEN_ROOT_PATH "${EMSCRIPTEN_ROOT_PATH}/../libexec" ABSOLUTE)
    endif()
endif()
include("${EMSCRIPTEN_ROOT_PATH}/cmake/Modules/Platform/Emscripten.cmake")
set(CMAKE_SYSTEM_PROCESSOR wasm32)
