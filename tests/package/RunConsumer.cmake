# Installs, then builds and runs a consumer.
# Arguments: BUILD_DIR, WORK, SOURCE, CONFIG, VERSION and the toolchain.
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

run("The installation" ${CMAKE_COMMAND} --install ${BUILD_DIR} --prefix ${prefix} --config ${CONFIG})
run("The configuration of the consumer" ${CMAKE_COMMAND} -S ${SOURCE} -B ${build} -G ${GENERATOR}
    -DCMAKE_MAKE_PROGRAM=${MAKE_PROGRAM} -DCMAKE_C_COMPILER=${C_COMPILER} -DCMAKE_CXX_COMPILER=${CXX_COMPILER}
    -DCMAKE_BUILD_TYPE=${CONFIG} -DQVN_REQUIRED_VERSION=${VERSION} -DCMAKE_PREFIX_PATH=${prefix} -DCMAKE_FIND_USE_PACKAGE_REGISTRY=OFF)
run("The build of the consumer" ${CMAKE_COMMAND} --build ${build} --config ${CONFIG})
run("The run of the consumer" ${CMAKE_CTEST_COMMAND} --test-dir ${build} -C ${CONFIG} --output-on-failure)