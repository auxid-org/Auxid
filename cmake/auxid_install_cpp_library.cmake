# Auxid: The Rigid C++ Platform.
#
# Copyright (C) 2026 I-A-S (ias@iasoft.dev)
# Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
#
# SPDX-License-Identifier: Apache-2.0 OR MIT
# This source code is licensed under the Apache License, Version 2.0, or the MIT License, at your option.
# Copies of both licenses are in the LICENSE-APACHE and LICENSE-MIT files at the root of this project.


# auxid_install_cpp_library(<target>
#     NAME <name>              the CMake package and its target: find_package(name), name::name
#     VERSION <x.y.z>
#     INCLUDE_DIR <dir>        the headers for other programs. The whole directory is installed
#     HEADERS <files...>       or only these, relative to INCLUDE_DIR
#     LIBRARIES <targets...>   other static libraries of the project that <target> needs, except libauxid
#     SYSTEM <names...>)       what else a program has to link, such as ws2_32, or "-framework Metal"
#
# Installs a static C++ library that uses Auxid inside, for programs that know nothing of Auxid. Its headers are plain
# C++: they include no header of Auxid and import no module. The program may be built with GCC or Clang (on Windows with
# cl or clang-cl), but with the same C++ standard library, and on Windows with the same /MD or /MT.
#
# `cmake --install <build directory> --component <name>` installs the libraries, the headers and the CMake package.
# libauxid lies next to the library, in a folder of its own. A program must not link two libraries that hold different
# versions of Auxid. For that, and for other compilers, give the library a C API: auxid_add_c_library.
function(auxid_install_cpp_library target)
    cmake_parse_arguments(PARSE_ARGV 1 arg "" "NAME;VERSION;INCLUDE_DIR" "HEADERS;LIBRARIES;SYSTEM")
    foreach(_needed IN ITEMS NAME VERSION INCLUDE_DIR)
        if(NOT arg_${_needed})
            message(FATAL_ERROR "auxid_install_cpp_library(${target}): ${_needed} is missing.")
        endif()
    endforeach()

    # An installed Auxid has the other name.
    set(_auxid libauxid)
    if(NOT TARGET libauxid)
        set(_auxid Auxid::libauxid)
    endif()
    foreach(_library IN ITEMS ${target} ${arg_LIBRARIES} ${_auxid})
        get_target_property(_type ${_library} TYPE)
        if(NOT _type STREQUAL "STATIC_LIBRARY")
            message(FATAL_ERROR "auxid_install_cpp_library(${target}): ${_library} is not a static library.")
        endif()
    endforeach()

    include(GNUInstallDirs)
    include(CMakePackageConfigHelpers)
    set(_libraries "${CMAKE_INSTALL_LIBDIR}/${arg_NAME}")
    set(_package "${CMAKE_INSTALL_LIBDIR}/cmake/${arg_NAME}")

    # The way from the package back to where everything is installed.
    string(REGEX REPLACE "[^/]+" ".." _up "${_package}/")

    # The package finds out what the system needs, because the build may have been made elsewhere.
    set(_text "include(CMakeFindDependencyMacro)\nfind_dependency(Threads)\n")
    string(APPEND _text "set(_system Threads::Threads \${CMAKE_DL_LIBS})\n")
    string(APPEND _text "if(WIN32)\n    list(APPEND _system advapi32)\nendif()\n\n")
    string(APPEND _text "if(NOT TARGET ${arg_NAME}::${arg_NAME})\n")
    # Begins with the last one, as each library links all that come after it.
    set(_after "\${_system}" ${arg_SYSTEM})
    set(_order ${target} ${arg_LIBRARIES} ${_auxid})
    list(REVERSE _order)
    foreach(_library IN LISTS _order)
        install(FILES "$<TARGET_FILE:${_library}>" DESTINATION "${_libraries}" COMPONENT ${arg_NAME})
        string(MAKE_C_IDENTIFIER "${_library}" _part)
        if("${_library}" STREQUAL "${target}")
            set(_part "${arg_NAME}")
        elseif("${_library}" STREQUAL "${_auxid}")
            set(_part "auxid")
        endif()
        string(APPEND _text
            "    add_library(${arg_NAME}::${_part} STATIC IMPORTED)\n"
            "    set_target_properties(${arg_NAME}::${_part} PROPERTIES\n"
            "        IMPORTED_LOCATION \"\${CMAKE_CURRENT_LIST_DIR}/${_up}${_libraries}/$<TARGET_FILE_NAME:${_library}>\"\n"
            "        INTERFACE_LINK_LIBRARIES \"${_after}\")\n")
        list(PREPEND _after "${arg_NAME}::${_part}")
    endforeach()
    string(APPEND _text
        "    set_target_properties(${arg_NAME}::${arg_NAME} PROPERTIES\n"
        "        INTERFACE_INCLUDE_DIRECTORIES \"\${CMAKE_CURRENT_LIST_DIR}/${_up}include\"\n"
        "        INTERFACE_COMPILE_FEATURES cxx_std_20)\n"
        "endif()\nunset(_system)\n")

    # The name of a file can depend on the configuration, such as Release.
    set(_out "${CMAKE_CURRENT_BINARY_DIR}/${arg_NAME}-package")
    file(GENERATE OUTPUT "${_out}/$<CONFIG>/${arg_NAME}Config.cmake" CONTENT "${_text}")
    # Before 1.0 every minor release may break the API.
    set(_compatible SameMajorVersion)
    if(arg_VERSION MATCHES "^0\\.")
        set(_compatible SameMinorVersion)
    endif()
    write_basic_package_version_file("${_out}/${arg_NAME}ConfigVersion.cmake"
        VERSION "${arg_VERSION}" COMPATIBILITY ${_compatible})
    install(FILES "${_out}/$<CONFIG>/${arg_NAME}Config.cmake" "${_out}/${arg_NAME}ConfigVersion.cmake"
        DESTINATION "${_package}" COMPONENT ${arg_NAME})

    if(arg_HEADERS)
        foreach(_header IN LISTS arg_HEADERS)
            cmake_path(GET _header PARENT_PATH _folder)
            install(FILES "${arg_INCLUDE_DIR}/${_header}" DESTINATION "include/${_folder}" COMPONENT ${arg_NAME})
        endforeach()
    else()
        install(DIRECTORY "${arg_INCLUDE_DIR}/" DESTINATION include COMPONENT ${arg_NAME})
    endif()
endfunction()
