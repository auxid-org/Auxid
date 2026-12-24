set(SRC_FILES
    "cpp/main.cpp"

    "cpp/memory/arena.cpp"
    "cpp/memory/arc.cpp"
    "cpp/memory/heap.cpp"
    "cpp/memory/function.cpp"
    "cpp/memory/foreign_thread.cpp"
    "cpp/memory/secure.cpp"
    "cpp/os/time.cpp"
    "cpp/os/env.cpp"
    "cpp/os/fs.cpp"
    "cpp/os/ipc.cpp"
    "cpp/os/proc.cpp"
    "cpp/os/dl.cpp"
    "cpp/core/result.cpp"
    "cpp/core/arithmetic.cpp"
    "cpp/core/test_filter.cpp"
    "cpp/core/fuzz_target.cpp"
    "cpp/thread/thread.cpp"

    "cpp/containers/vec.cpp"
    "cpp/containers/string.cpp"
    "cpp/containers/string_view.cpp"
    "cpp/containers/ascii.cpp"
    "cpp/containers/format.cpp"
    "cpp/containers/option.cpp"
    "cpp/containers/bounds.cpp"
    "cpp/containers/hash_base.cpp"
    "cpp/containers/hash_map.cpp"
    "cpp/containers/hash_set.cpp"
    "cpp/containers/pair.cpp"
    "cpp/containers/guid.cpp"
    "cpp/containers/iterator_concepts.cpp"
    "cpp/containers/slot_map.cpp"
    "cpp/containers/sort.cpp"
    "cpp/containers/out_of_memory.cpp"
)

add_executable(TestSuite ${SRC_FILES})
target_precompile_headers(TestSuite PRIVATE
    <new>
    <vector>
)
target_link_libraries(TestSuite PRIVATE libauxid libauxid-test)
if(Auxid_BUILD_SHARED AND WIN32)
    add_custom_command(TARGET TestSuite POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            $<TARGET_RUNTIME_DLLS:TestSuite>
            $<TARGET_FILE_DIR:TestSuite>
        COMMAND_EXPAND_LISTS
    )
endif()
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND WIN32)
    # Runtime DLLs must stay dynamic (see the mingw toolchain file for the
    # rpmalloc/emutls recursion that static linking causes). Pin the
    # toolchain's exact DLLs beside the exe so they never resolve from PATH.
    get_filename_component(_auxid_mingw_bin "${CMAKE_CXX_COMPILER}" DIRECTORY)
    foreach(_auxid_runtime_dll libstdc++-6.dll libgcc_s_seh-1.dll libwinpthread-1.dll)
        if(EXISTS "${_auxid_mingw_bin}/${_auxid_runtime_dll}")
            add_custom_command(TARGET TestSuite POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    "${_auxid_mingw_bin}/${_auxid_runtime_dll}"
                    $<TARGET_FILE_DIR:TestSuite>
            )
        endif()
    endforeach()
endif()
set_target_properties(TestSuite PROPERTIES CXX_SCAN_FOR_MODULES ON)
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_link_options(TestSuite PRIVATE "LINKER:--allow-multiple-definition")
endif()
add_test(NAME TestSuite COMMAND TestSuite)

# Threads that use the heap for the first time at the same moment. WebAssembly builds do not have this allocator.
if(NOT EMSCRIPTEN)
    find_package(Threads REQUIRED)
    add_executable(HeapStart
        "cpp/heap_start/main.cpp"
        "${PROJECT_SOURCE_DIR}/src/c/vendor/rpmalloc/rpmalloc.c"
    )
    target_include_directories(HeapStart PRIVATE "${PROJECT_SOURCE_DIR}/src/h/vendor")
    # Does not take over malloc, which the threads themselves use before they start.
    target_compile_definitions(HeapStart PRIVATE ENABLE_OVERRIDE=0)
    target_link_libraries(HeapStart PRIVATE Threads::Threads)
    set_target_properties(HeapStart PROPERTIES CXX_SCAN_FOR_MODULES OFF)
    set_source_files_properties("${PROJECT_SOURCE_DIR}/src/c/vendor/rpmalloc/rpmalloc.c" PROPERTIES
        COMPILE_OPTIONS "$<IF:$<BOOL:${MSVC}>,/clang:-w,-w>"
        COMPILE_DEFINITIONS "$<$<PLATFORM_ID:Linux>:_DEFAULT_SOURCE>;$<$<PLATFORM_ID:Linux>:_GNU_SOURCE>")
    add_test(NAME HeapStart COMMAND HeapStart)
endif()

# Arguments, standard input and standard output. In the directory of TestSuite, next to its DLLs.
if(NOT EMSCRIPTEN)
    add_executable(Console "cpp/console/main.cpp")
    target_link_libraries(Console PRIVATE libauxid)
    set_target_properties(Console PROPERTIES CXX_SCAN_FOR_MODULES ON)
    if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
        target_link_options(Console PRIVATE "LINKER:--allow-multiple-definition")
    endif()
    add_dependencies(Console TestSuite)
    add_test(NAME Console COMMAND ${CMAKE_COMMAND}
        "-DPROGRAM=$<TARGET_FILE:Console>"
        "-DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/cpp/console/input.txt"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/cpp/console/run.cmake")
endif()
