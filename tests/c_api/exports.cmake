# Auxid: The Rigid C++ Platform.
#
# Copyright (C) 2026 I-A-S (ias@iasoft.dev)
# Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
#
# SPDX-License-Identifier: Apache-2.0 OR MIT
# This source code is licensed under the Apache License, Version 2.0, or the MIT License, at your option.
# Copies of both licenses are in the LICENSE-APACHE and LICENSE-MIT files at the root of this project.


# Fails if the shared library offers a function that is not part of its C API.
execute_process(COMMAND "${NM}" -g ${DYNAMIC} --defined-only "${LIBRARY}" OUTPUT_VARIABLE symbols COMMAND_ERROR_IS_FATAL ANY)
string(REGEX MATCHALL "[^ \n]+\n" names "${symbols}\n")
set(found 0)
foreach(name IN LISTS names)
    string(STRIP "${name}" name)
    if(name MATCHES "^_?words_")
        math(EXPR found "${found} + 1")
    else()
        message(SEND_ERROR "The library also exports ${name}")
    endif()
endforeach()
if(NOT found EQUAL 7)
    message(SEND_ERROR "The library exports ${found} functions of its API, and not 7:\n${symbols}")
endif()
