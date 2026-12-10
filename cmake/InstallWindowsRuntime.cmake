# Copies the DLLs the installed library imports beside it.
# The install script gives QVN_STAGE_EXECUTABLE, QVN_STAGE_OBJDUMP, QVN_STAGE_SEARCH_DIRS and QVN_STAGE_SCRIPT.
execute_process(COMMAND "${CMAKE_COMMAND}" "-DEXECUTABLE=${QVN_STAGE_EXECUTABLE}" "-DOBJDUMP=${QVN_STAGE_OBJDUMP}"
    "-DSEARCH_DIRS=${QVN_STAGE_SEARCH_DIRS}" -P "${QVN_STAGE_SCRIPT}" RESULT_VARIABLE qvn_staged ERROR_VARIABLE qvn_stage_output)
if(NOT qvn_staged EQUAL 0)
    message(FATAL_ERROR "The runtime of ${QVN_STAGE_EXECUTABLE} could not be installed: ${qvn_stage_output}")
endif()
