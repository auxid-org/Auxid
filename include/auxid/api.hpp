// Auxid: The Rigid C++ Platform.
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// SPDX-License-Identifier: Apache-2.0 OR MIT
// This source code is licensed under the Apache License, Version 2.0, or the MIT License, at your option.
// Copies of both licenses are in the LICENSE-APACHE and LICENSE-MIT files at the root of this project.

#pragma once

#if defined(AUXID_SHARED_BUILD)
#  if defined(_WIN32) || defined(__CYGWIN__)
#    if defined(AUXID_BUILDING_LIBRARY)
#      define AUXID_API __declspec(dllexport)
#    else
#      define AUXID_API __declspec(dllimport)
#    endif
#  elif defined(AUXID_BUILDING_LIBRARY)
#    define AUXID_API __attribute__((visibility("default")))
#  else
#    define AUXID_API
#  endif
#else
#  define AUXID_API
#endif
