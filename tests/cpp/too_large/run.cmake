# Runs PROGRAM with WHAT. It has to stop, and say why. A crash is not enough: that is what the mistake does.
execute_process(COMMAND ${EMULATOR} ${PROGRAM} ${WHAT}
    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE output TIMEOUT 20)
if(result EQUAL 0 OR NOT output MATCHES "too many elements|too long|too many entries|length_error")
    message(FATAL_ERROR "${WHAT} was not stopped: ${result} ${output}")
endif()
