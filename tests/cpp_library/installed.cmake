# Installs the library, and builds and runs a program that knows nothing of Auxid.
function(run)
    execute_process(COMMAND ${ARGV} RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE output)
    if(NOT result EQUAL 0)
        message(FATAL_ERROR "${ARGV}\nreturned ${result}:\n${output}")
    endif()
endfunction()

file(REMOVE_RECURSE "${WORK}")
run("${CMAKE_COMMAND}" --install "${BUILD}" --config "${CONFIG}" --component phrases --prefix "${WORK}/first")
# The package has to work from another place too.
file(RENAME "${WORK}/first" "${WORK}/moved")

file(GLOB_RECURSE installed RELATIVE "${WORK}/moved" "${WORK}/moved/*")
if(installed MATCHES "\\.hpp" AND NOT installed MATCHES "auxid/")
else()
    message(FATAL_ERROR "The headers are wrong: ${installed}")
endif()

if("${GENERATOR}" MATCHES "Multi-Config")
    set(GENERATOR "Ninja")
endif()
run("${CMAKE_COMMAND}" -S "${SOURCE}" -B "${WORK}/build" -G "${GENERATOR}" "-DCMAKE_MAKE_PROGRAM=${MAKE}"
    "-DCMAKE_BUILD_TYPE=${CONFIG}" "-DCMAKE_C_COMPILER=${C}" "-DCMAKE_CXX_COMPILER=${CXX}"
    "-DCMAKE_TOOLCHAIN_FILE=${TOOLCHAIN}" "-DCMAKE_CXX_FLAGS=${FLAGS}" "-DCMAKE_PREFIX_PATH=${WORK}/moved")
run("${CMAKE_COMMAND}" --build "${WORK}/build")
run("${CMAKE_CTEST_COMMAND}" --test-dir "${WORK}/build" --output-on-failure -C "${CONFIG}")
