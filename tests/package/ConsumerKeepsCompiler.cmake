# The consumer test puts its compiler's folder on PATH.
execute_process(COMMAND "${CTEST}" --test-dir "${BUILD}" --show-only=json-v1 -R "^package_consumer$"
    OUTPUT_VARIABLE listed ERROR_VARIABLE listed RESULT_VARIABLE status)
if(NOT status EQUAL 0)
    message(FATAL_ERROR "ctest could not list package_consumer: ${status}")
endif()
string(FIND "${listed}" "PATH=path_list_prepend:${FOLDER}" at)
if(at EQUAL -1)
    message(FATAL_ERROR "package_consumer does not put ${FOLDER} on its PATH, which the safe runner reduces to the system folders.")
endif()
