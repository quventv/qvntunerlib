function(refuses frequency duration)
    execute_process(COMMAND "${PROBE}" --stream __absent_fixture_device__ "${frequency}" "${duration}"
        RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE diagnostic TIMEOUT 10)
    if(NOT "${status}" STREQUAL "2" OR NOT diagnostic MATCHES "usage: qvn_tuner_probe --stream")
        message(FATAL_ERROR "Invalid stream arguments were not refused at parsing")
    endif()
endfunction()

refuses("546000000MHz" "10")
refuses("546000000" "10s")
refuses("546000000" "0")
refuses("546000000" "601")
