# Auxid: The Rigid C++ Platform.
#
# Copyright (C) 2026 I-A-S (ias@iasoft.dev)
# Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
#
# SPDX-License-Identifier: Apache-2.0 OR MIT
# This source code is licensed under the Apache License, Version 2.0, or the MIT License, at your option.
# Copies of both licenses are in the LICENSE-APACHE and LICENSE-MIT files at the root of this project.

# auxid_add_c_library(<target>
#     NAME <name>              the file name and the CMake package: name.dll, libname.so, find_package(name)
#     PREFIX <prefix>          the library exports the functions that start with this, and nothing else
#     VERSION <x.y.z>
#     SOURCES <files...>       the C API over the C++ library
#     INCLUDE_DIR <dir>        the C headers. The whole directory is installed
#     HEADERS <files...>       or only these, relative to INCLUDE_DIR
#     LINK <targets...>)       the C++ library and what else the sources need
#
# Adds a shared library with a C API, which a program of any C or C++ compiler can use. Auxid, the C++ library and, on
# Linux, the C++ standard library are inside it. While the sources compile, <NAME>_SHARED_BUILD and
# <NAME>_BUILDING_LIBRARY are defined (the name in upper case); CMake users get <NAME>_SHARED_BUILD.
#
# The files go to <build directory>/<name>-c, so that name.lib does not collide with that of a static library.
# `cmake --install <build directory> --component <name>` installs the library, the headers and the CMake package.
function(auxid_add_c_library target)
    cmake_parse_arguments(PARSE_ARGV 1 arg "" "NAME;PREFIX;VERSION;INCLUDE_DIR" "SOURCES;HEADERS;LINK")
    foreach(_needed IN ITEMS NAME PREFIX VERSION INCLUDE_DIR SOURCES LINK)
        if(NOT arg_${_needed})
            message(FATAL_ERROR "auxid_add_c_library(${target}): ${_needed} is missing.")
        endif()
    endforeach()
    if(EMSCRIPTEN)
        message(FATAL_ERROR "auxid_add_c_library(${target}): WebAssembly has no shared libraries. Link statically.")
    endif()

    string(MAKE_C_IDENTIFIER "${arg_NAME}" _macro)
    string(TOUPPER "${_macro}" _macro)

    # Before 1.0 every minor release may break the API, so it is part of the name that programs look for.
    string(REGEX MATCH "^([0-9]+)\\.([0-9]+)" _abi "${arg_VERSION}")
    if(NOT CMAKE_MATCH_1 EQUAL 0)
        set(_abi "${CMAKE_MATCH_1}")
    endif()

    add_library(${target} SHARED ${arg_SOURCES})
    target_link_libraries(${target} PRIVATE ${arg_LINK})
    target_include_directories(${target} PUBLIC
        "$<BUILD_INTERFACE:${arg_INCLUDE_DIR}>" "$<INSTALL_INTERFACE:include>")
    target_compile_definitions(${target} PUBLIC ${_macro}_SHARED_BUILD PRIVATE ${_macro}_BUILDING_LIBRARY)
    set(_out "${CMAKE_BINARY_DIR}/${arg_NAME}-c/$<CONFIG>")
    set_target_properties(${target} PROPERTIES
        OUTPUT_NAME "${arg_NAME}"
        EXPORT_NAME "${arg_NAME}"
        VERSION "${arg_VERSION}"
        SOVERSION "${_abi}"
        CXX_SCAN_FOR_MODULES ON
        C_VISIBILITY_PRESET hidden
        CXX_VISIBILITY_PRESET hidden
        VISIBILITY_INLINES_HIDDEN ON
        RUNTIME_OUTPUT_DIRECTORY "${_out}"
        LIBRARY_OUTPUT_DIRECTORY "${_out}"
        ARCHIVE_OUTPUT_DIRECTORY "${_out}"
    )

    # The static libraries inside have to be built for a shared one.
    foreach(_library IN ITEMS libauxid ${arg_LINK})
        if(TARGET ${_library})
            get_target_property(_type ${_library} TYPE)
            get_target_property(_imported ${_library} IMPORTED)
            if(_type STREQUAL "STATIC_LIBRARY" AND NOT _imported)
                set_target_properties(${_library} PROPERTIES POSITION_INDEPENDENT_CODE ON)
            endif()
        endif()
    endforeach()

    # On Windows, only functions with __declspec(dllexport) leave a DLL. Elsewhere, the symbols of the static libraries
    # inside would leave as well.
    set(_exports "${CMAKE_CURRENT_BINARY_DIR}/${target}.exports")
    if(CMAKE_SYSTEM_NAME STREQUAL "Darwin")
        file(CONFIGURE OUTPUT "${_exports}" CONTENT "_${arg_PREFIX}*\n")
        target_link_options(${target} PRIVATE "LINKER:-exported_symbols_list,${_exports}")
        set_target_properties(${target} PROPERTIES LINK_DEPENDS "${_exports}")
    elseif(NOT WIN32)
        file(CONFIGURE OUTPUT "${_exports}" CONTENT "{ global: ${arg_PREFIX}*; local: *; };\n")
        target_link_options(${target} PRIVATE "LINKER:--version-script=${_exports}")
        # The heap cleans up when a thread ends, so its code has to stay: dlclose() leaves the library in memory.
        target_link_options(${target} PRIVATE "LINKER:-z,nodelete")
        # The functions of the sanitizers are in the program. ThreadSanitizer also has to see how the C++ library makes a
        # static object once, and cannot if this library has its own copy.
        if(NOT AUXID_SANITIZER)
            target_link_options(${target} PRIVATE -static-libstdc++ -static-libgcc "LINKER:--no-undefined")
        endif()
        set_target_properties(${target} PROPERTIES LINK_DEPENDS "${_exports}")
    endif()

    include(GNUInstallDirs)
    include(CMakePackageConfigHelpers)
    set(_package "${CMAKE_INSTALL_LIBDIR}/cmake/${arg_NAME}")
    install(TARGETS ${target} EXPORT ${arg_NAME}Targets COMPONENT ${arg_NAME}
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR} COMPONENT ${arg_NAME}
        LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR} COMPONENT ${arg_NAME}
        ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR} COMPONENT ${arg_NAME})
    if(arg_HEADERS)
        foreach(_header IN LISTS arg_HEADERS)
            cmake_path(GET _header PARENT_PATH _folder)
            install(FILES "${arg_INCLUDE_DIR}/${_header}" DESTINATION "include/${_folder}" COMPONENT ${arg_NAME})
        endforeach()
    else()
        install(DIRECTORY "${arg_INCLUDE_DIR}/" DESTINATION include COMPONENT ${arg_NAME})
    endif()
    install(EXPORT ${arg_NAME}Targets NAMESPACE ${arg_NAME}:: DESTINATION "${_package}" COMPONENT ${arg_NAME})
    set(_config "${CMAKE_CURRENT_BINARY_DIR}/${arg_NAME}Config.cmake")
    file(CONFIGURE OUTPUT "${_config}" CONTENT "include(\"\${CMAKE_CURRENT_LIST_DIR}/${arg_NAME}Targets.cmake\")\n" @ONLY)
    if(_abi MATCHES "\\.")
        set(_compatible SameMinorVersion)
    else()
        set(_compatible SameMajorVersion)
    endif()
    write_basic_package_version_file("${CMAKE_CURRENT_BINARY_DIR}/${arg_NAME}ConfigVersion.cmake"
        VERSION "${arg_VERSION}" COMPATIBILITY ${_compatible})
    install(FILES "${_config}" "${CMAKE_CURRENT_BINARY_DIR}/${arg_NAME}ConfigVersion.cmake"
        DESTINATION "${_package}" COMPONENT ${arg_NAME})
endfunction()
