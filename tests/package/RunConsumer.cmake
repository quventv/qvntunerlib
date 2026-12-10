# Installs, then builds and runs a consumer.
# Arguments: BUILD_DIR, WORK, SOURCE, CONFIG, VERSION, TABLE and the toolchain.
cmake_minimum_required(VERSION 3.31)

if(NOT CONFIG)
    set(CONFIG Release)
endif()
set(prefix ${WORK}/prefix)
set(build ${WORK}/build)
file(REMOVE_RECURSE ${WORK})

# Runs a step and stops with its output.
function(run step)
    execute_process(COMMAND ${ARGN} RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE output)
    if(NOT status EQUAL 0)
        message(FATAL_ERROR "${step} failed with ${status}:\n${output}")
    endif()
endfunction()

string(REPLACE "|" ";" consumer_arguments "${ARGUMENTS}")
string(REPLACE "|" ";" table "${TABLE}")

run("The installation" ${CMAKE_COMMAND} --install ${BUILD_DIR} --prefix ${prefix} --config ${CONFIG})

# Each namespace the targets link has its package.
file(GLOB_RECURSE targets_file ${prefix}/*/qvntunerTargets.cmake)
file(GLOB_RECURSE config_file ${prefix}/*/qvntunerConfig.cmake)
if(NOT targets_file OR NOT config_file)
    message(FATAL_ERROR "The installation holds no configuration of the package.")
endif()
file(READ ${targets_file} targets_text)
file(READ ${config_file} config_text)
string(REGEX MATCHALL "[A-Za-z0-9_]+::" spaces "${targets_text}")
list(REMOVE_DUPLICATES spaces)
list(REMOVE_ITEM spaces "qvntuner::")
foreach(space IN LISTS spaces)
    string(REGEX REPLACE "::$" "" space "${space}")
    set(package_arguments)
    foreach(entry IN LISTS table)
        if(entry MATCHES "^${space}=(.*)$")
            set(package_arguments "${CMAKE_MATCH_1}")
        endif()
    endforeach()
    if(NOT package_arguments)
        message(FATAL_ERROR "The installed targets link ${space}::, which the table of packages does not name.")
    endif()
    string(FIND "${config_text}" "find_dependency(${package_arguments})" at)
    if(at EQUAL -1)
        message(FATAL_ERROR "The installed configuration lacks find_dependency(${package_arguments}) for ${space}::.")
    endif()
endforeach()

run("The configuration of the consumer" ${CMAKE_COMMAND} -S ${SOURCE} -B ${build} -G ${GENERATOR} ${consumer_arguments}
    -DCMAKE_MAKE_PROGRAM=${MAKE_PROGRAM} -DCMAKE_C_COMPILER=${C_COMPILER} -DCMAKE_CXX_COMPILER=${CXX_COMPILER}
    -DCMAKE_BUILD_TYPE=${CONFIG} -DQVN_REQUIRED_VERSION=${VERSION} -DCMAKE_PREFIX_PATH=${prefix} -DCMAKE_FIND_USE_PACKAGE_REGISTRY=OFF)
run("The build of the consumer" ${CMAKE_COMMAND} --build ${build} --config ${CONFIG})
run("The run of the consumer" ${CMAKE_CTEST_COMMAND} --test-dir ${build} -C ${CONFIG} --output-on-failure)