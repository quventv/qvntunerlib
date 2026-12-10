# Configures the helpers project for each case.
# Arguments: SOURCE, WORK, MODULE, GENERATOR and MAKE_PROGRAM.
cmake_minimum_required(VERSION 3.31)

# Runs a case and stops on a wrong outcome.
function(expect_case name outcome message_text)
    set(folder ${WORK}/${name})
    file(REMOVE_RECURSE ${folder})
    execute_process(COMMAND ${CMAKE_COMMAND} -S ${SOURCE} -B ${folder} -G ${GENERATOR} -DCMAKE_MAKE_PROGRAM=${MAKE_PROGRAM}
            -DCASE=${name} -DMODULE=${MODULE}
        RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE output)
    if(outcome STREQUAL "accepted" AND NOT status EQUAL 0)
        message(FATAL_ERROR "The case ${name} was refused:\n${output}")
    endif()
    if(outcome STREQUAL "refused")
        if(status EQUAL 0)
            message(FATAL_ERROR "The case ${name} was accepted, and must be refused.")
        endif()
        string(FIND "${output}" "${message_text}" at)
        if(at EQUAL -1)
            message(FATAL_ERROR "The case ${name} was refused without saying '${message_text}':\n${output}")
        endif()
    endif()
endfunction()

expect_case(known accepted "")
expect_case(second_target refused "no package is named for it")
expect_case(tree_include refused "would install a path of the tree")
expect_case(hidden_include accepted "")
# A Windows drive letter has either case.
if(CMAKE_HOST_WIN32)
    expect_case(tree_include_other_case refused "would install a path of the tree")
endif()
