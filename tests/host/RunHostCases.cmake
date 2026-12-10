# Starts the host for each case.
# Arguments: HOST and WORK, a folder the cases may use.
cmake_minimum_required(VERSION 3.31)

file(REMOVE_RECURSE ${WORK})
file(MAKE_DIRECTORY ${WORK})
# A file where a folder is wanted.
file(WRITE ${WORK}/blocker "")

# Stops when a stream lacks the text a case names.
function(require_text name stream text actual output errors)
    if(text)
        string(FIND "${actual}" "${text}" at)
        if(at EQUAL -1)
            message(FATAL_ERROR "${name}: the ${stream} lacks '${text}'.\n${output}\n${errors}")
        endif()
    endif()
endfunction()

# Runs the host and checks its status and texts.
# Keywords: STATUS, ARGS, ENV, STDOUT and STDERR.
function(host_case name)
    cmake_parse_arguments(PARSE_ARGV 1 case "" "STATUS;STDOUT;STDERR" "ARGS;ENV")
    execute_process(COMMAND ${CMAKE_COMMAND} -E env ${case_ENV} ${HOST} ${case_ARGS}
        RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE errors TIMEOUT 60)
    if(NOT status EQUAL case_STATUS)
        message(FATAL_ERROR "${name}: the host ended with ${status}, not ${case_STATUS}.\n${output}\n${errors}")
    endif()
    require_text("${name}" "output" "${case_STDOUT}" "${output}" "${output}" "${errors}")
    require_text("${name}" "errors" "${case_STDERR}" "${errors}" "${output}" "${errors}")
endfunction()

host_case("version" STATUS 0 ARGS --version STDOUT "qvntuner ")
host_case("build information" STATUS 0 ARGS --build-info STDOUT "\"sourceCommit\"")
host_case("runtime check" STATUS 0 ARGS --check-runtime STDOUT "runtime ready")
host_case("unknown option" STATUS 2 ARGS --no-such-option STDERR "usage: qvntuner")
host_case("unknown service argument" STATUS 2 ARGS --remove-service --no-such-argument STDERR "unsupported service registration argument")
host_case("backend that is not a word" STATUS 2 ARGS --backend no-such-backend STDERR "not a value of --backend")
# A word the build does not hold ends the host.
host_case("backend not held" STATUS 2 ARGS --backend nosuchbackend STDERR "this build holds")
host_case("short token" STATUS 2 ENV QVNTUNER_TOKEN=short ARGS --backend nosuchbackend STDERR "QVNTUNER_TOKEN is shorter")
host_case("data folder that cannot be made" STATUS 2 ARGS --backend nosuchbackend --data ${WORK}/blocker/data
    STDERR "Data log unavailable")

# Removal runs only where it cannot meet a real service.
if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Darwin")
    host_case("removal on macOS" STATUS 2 ARGS --remove-service --user STDERR "unsupported on macOS")
elseif(CMAKE_HOST_SYSTEM_NAME STREQUAL "Linux")
    host_case("removal of an absent unit" STATUS 2 ENV XDG_CONFIG_HOME=${WORK}/config HOME=${WORK}/home
        ARGS --remove-service --user STDERR "not a regular qvntuner service file")
endif()