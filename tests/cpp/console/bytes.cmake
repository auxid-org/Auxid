# Line breaks, a zero, 0x1A and what comes after it have to arrive unchanged, on every system.
execute_process(COMMAND "${PROGRAM}" bytes INPUT_FILE "${INPUT}" OUTPUT_FILE "${OUTPUT}" RESULT_VARIABLE result)
file(READ "${INPUT}" expected HEX)
file(READ "${OUTPUT}" output HEX)
if(NOT result EQUAL 0 OR NOT output STREQUAL expected)
    message(FATAL_ERROR "Console returned ${result} and wrote [${output}] instead of [${expected}]")
endif()
