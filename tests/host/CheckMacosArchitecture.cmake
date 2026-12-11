# Checks that a folder without a Mach-O file is refused.
file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}/empty" "${WORK}/text")
file(WRITE "${WORK}/text/readme.txt" "not a binary\n")
foreach(folder IN ITEMS empty text)
    execute_process(COMMAND "${BASH}" "${SCRIPT}" arm64 "${WORK}/${folder}"
        RESULT_VARIABLE status OUTPUT_QUIET ERROR_QUIET)
    if(NOT status EQUAL 3)
        message(FATAL_ERROR "The folder '${folder}' without a Mach-O file ended with '${status}', not 3.")
    endif()
endforeach()
file(REMOVE_RECURSE "${WORK}")
