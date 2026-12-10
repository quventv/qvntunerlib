# Finds TSDuck as each kind of generator does.
# Arguments: SOURCE, WORK, MODULE_PATH and MAKE_PROGRAM.
cmake_minimum_required(VERSION 3.31)

# Lays out the folders the installer makes, with empty libraries.
set(root ${WORK}/tsduck)
file(REMOVE_RECURSE ${WORK})
file(WRITE ${root}/include/tscore/tsVersion.h "#define TS_VERSION_MAJOR 3\n#define TS_VERSION_MINOR 45\n#define TS_COMMIT 1\n")
file(WRITE ${root}/include/tsduck/tsTuner.h "")
foreach(configuration IN ITEMS Debug Release)
    foreach(library IN ITEMS tscore tsduck)
        file(WRITE ${root}/lib/${configuration}-Win64/${library}.lib "")
    endforeach()
endforeach()

# Runs a configuration and returns what it printed.
function(configure_as name generator)
    execute_process(COMMAND ${CMAKE_COMMAND} -E env TSDUCK=${root}
            ${CMAKE_COMMAND} -S ${SOURCE} -B ${WORK}/${name} -G ${generator} -DCMAKE_MAKE_PROGRAM=${MAKE_PROGRAM}
            -DMODULE_PATH=${MODULE_PATH} ${ARGN}
        RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE output)
    if(NOT status EQUAL 0)
        message(FATAL_ERROR "The case ${name} did not configure:\n${output}")
    endif()
    set(printed "${output}" PARENT_SCOPE)
endfunction()

configure_as(multi "Ninja Multi-Config")
if(NOT printed MATCHES "debug=\\[[^]]*Debug-Win64[^]]*\\] release=\\[[^]]*Release-Win64[^]]*\\]")
    message(FATAL_ERROR "A generator of several configurations lost a library:\n${printed}")
endif()
configure_as(debug Ninja -DCMAKE_BUILD_TYPE=Debug)
if(NOT printed MATCHES "single=\\[[^]]*Debug-Win64[^]]*\\]")
    message(FATAL_ERROR "A Debug build did not take the Debug library:\n${printed}")
endif()
configure_as(release Ninja -DCMAKE_BUILD_TYPE=Release)
if(NOT printed MATCHES "single=\\[[^]]*Release-Win64[^]]*\\]")
    message(FATAL_ERROR "A Release build did not take the Release library:\n${printed}")
endif()
