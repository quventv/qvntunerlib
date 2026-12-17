# Checks that the probe refuses a stream request at parsing.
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

# Too few arguments name the usage.
execute_process(COMMAND "${PROBE}" __absent_fixture_device__
    RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE diagnostic TIMEOUT 10)
if(NOT "${status}" STREQUAL "2" OR NOT diagnostic MATCHES "usage: qvn_tuner_probe <device>")
    message(FATAL_ERROR "A command line with no carrier did not name the usage")
endif()

# A bad frequency is named and refused.
execute_process(COMMAND "${PROBE}" __absent_fixture_device__ 546000000x
    RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE diagnostic TIMEOUT 10)
if(NOT "${status}" STREQUAL "2" OR NOT diagnostic MATCHES "not a broadcast frequency in hertz: 546000000x")
    message(FATAL_ERROR "A bad frequency was not named and refused")
endif()

# A stream of an absent device does not start.
execute_process(COMMAND "${PROBE}" --stream __absent_fixture_device__ 546000000 1
    RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE diagnostic TIMEOUT 20)
if(NOT "${status}" STREQUAL "1" OR NOT output MATCHES "not started: ")
    message(FATAL_ERROR "A stream of an absent device did not say it did not start")
endif()

# A scan of an absent device skips its carrier.
execute_process(COMMAND "${PROBE}" __absent_fixture_device__ 546000000
    RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE diagnostic TIMEOUT 30)
if("${status}" STREQUAL "2" OR NOT output MATCHES "skipped 546000000: ")
    message(FATAL_ERROR "A scan of an absent device did not skip its carrier")
endif()
