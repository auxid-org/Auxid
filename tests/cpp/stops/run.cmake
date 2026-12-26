# Runs PROGRAM with WHAT. It has to end by itself, with an error.
execute_process(COMMAND ${EMULATOR} ${PROGRAM} ${WHAT}
    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE output TIMEOUT 20)
if(result EQUAL 0 OR result MATCHES "timeout")
    message(FATAL_ERROR "${WHAT}: ${result} ${output}")
endif()
if(WHAT STREQUAL "panic" AND NOT output MATCHES "it gives up")
    message(FATAL_ERROR "${WHAT} did not say why: ${result} ${output}")
endif()
