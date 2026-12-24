execute_process(
    COMMAND "${PROGRAM}" plain "two words" "" "a \"quote\"" "ends with \\" "\\\\\"" "tab\there" "C:\\dir\\file"
    INPUT_FILE "${INPUT}"
    OUTPUT_VARIABLE output
    RESULT_VARIABLE result
)
if(NOT result EQUAL 0 OR NOT output STREQUAL "printed\n")
    message(FATAL_ERROR "Console returned ${result} and printed [${output}]")
endif()
