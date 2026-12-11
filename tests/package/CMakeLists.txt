# Projects outside the tree use the installed package.
# The consumer finds packages where this build did.
set(consumer_arguments)
if(CMAKE_TOOLCHAIN_FILE)
    list(APPEND consumer_arguments -DCMAKE_TOOLCHAIN_FILE=${CMAKE_TOOLCHAIN_FILE} -DVCPKG_MANIFEST_MODE=OFF)
    foreach(variable IN ITEMS VCPKG_TARGET_TRIPLET VCPKG_HOST_TRIPLET VCPKG_INSTALLED_DIR)
        if(DEFINED ${variable})
            list(APPEND consumer_arguments -D${variable}=${${variable}})
        endif()
    endforeach()
endif()
foreach(variable IN ITEMS TSDuck_LIBRARY TSDuck_CORE_LIBRARY TSDuck_INCLUDE_DIR TSDuck_CORE_INCLUDE_DIR)
    if(DEFINED ${variable})
        list(APPEND consumer_arguments -D${variable}=${${variable}})
    endif()
endforeach()
foreach(package IN LISTS QVN_PACKAGE_NAMES)
    if(DEFINED ${package}_DIR)
        list(APPEND consumer_arguments -D${package}_DIR=${${package}_DIR})
    endif()
endforeach()
# The consumer links the sanitizer or coverage runtime too.
if(NOT MSVC)
    foreach(flags IN ITEMS CMAKE_CXX_FLAGS CMAKE_C_FLAGS CMAKE_EXE_LINKER_FLAGS CMAKE_SHARED_LINKER_FLAGS)
        if(${flags})
            list(APPEND consumer_arguments "-D${flags}=${${flags}}")
        endif()
    endforeach()
endif()
string(REPLACE ";" "|" consumer_arguments "${consumer_arguments}")

# A fuzzing build instruments libraries the consumer does not.
if(QVN_FUZZ)
    message(STATUS "The package tests are not registered in a fuzzing build.")
    return()
endif()
add_test(NAME package_consumer
    COMMAND ${CMAKE_COMMAND}
        -DBUILD_DIR=${CMAKE_BINARY_DIR}
        -DSOURCE_ROOT=${PROJECT_SOURCE_DIR}
        -DWORK=${CMAKE_CURRENT_BINARY_DIR}/consumer
        -DSOURCE=${CMAKE_CURRENT_SOURCE_DIR}/consumer
        -DCONFIG=$<CONFIG>
        -DVERSION=${PROJECT_VERSION}
        -DARGUMENTS=${consumer_arguments}
        -DMODULE=${PROJECT_SOURCE_DIR}/cmake/QvnPackageClosure.cmake
        -DGENERATOR=${CMAKE_GENERATOR}
        -DMAKE_PROGRAM=${CMAKE_MAKE_PROGRAM}
        -DC_COMPILER=${CMAKE_C_COMPILER}
        -DCXX_COMPILER=${CMAKE_CXX_COMPILER}
        -P ${CMAKE_CURRENT_SOURCE_DIR}/RunConsumer.cmake)
set_tests_properties(package_consumer PROPERTIES TIMEOUT 60 LABELS package)
if(WIN32)
    # The safe runner keeps only system folders on PATH.
    get_filename_component(_qvn_compiler_folder "${CMAKE_C_COMPILER}" DIRECTORY)
    set_tests_properties(package_consumer PROPERTIES ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${_qvn_compiler_folder}")
    add_test(NAME package_consumer_keeps_its_compiler COMMAND ${CMAKE_COMMAND} "-DCTEST=${CMAKE_CTEST_COMMAND}"
        "-DBUILD=${CMAKE_CURRENT_BINARY_DIR}" "-DFOLDER=${_qvn_compiler_folder}" -P ${CMAKE_CURRENT_SOURCE_DIR}/ConsumerKeepsCompiler.cmake)
    set_tests_properties(package_consumer_keeps_its_compiler PROPERTIES TIMEOUT 60)
endif()

# Targets made for the purpose test the package names.
add_test(NAME package_dependencies
    COMMAND ${CMAKE_COMMAND}
        -DSOURCE=${CMAKE_CURRENT_SOURCE_DIR}/dependencies
        -DWORK=${CMAKE_CURRENT_BINARY_DIR}/dependencies
        -DMODULE=${PROJECT_SOURCE_DIR}/cmake/QvnPackageClosure.cmake
        -DGENERATOR=${CMAKE_GENERATOR}
        -DMAKE_PROGRAM=${CMAKE_MAKE_PROGRAM}
        -P ${CMAKE_CURRENT_SOURCE_DIR}/RunDependencies.cmake)
set_tests_properties(package_dependencies PROPERTIES TIMEOUT 90 LABELS package)

# TSDuck on Windows keeps a folder per configuration.
if(WIN32)
    add_test(NAME package_find_tsduck
        COMMAND ${CMAKE_COMMAND}
            -DSOURCE=${CMAKE_CURRENT_SOURCE_DIR}/tsduck
            -DWORK=${CMAKE_CURRENT_BINARY_DIR}/tsduck
            -DMODULE_PATH=${PROJECT_SOURCE_DIR}/cmake
            -DMAKE_PROGRAM=${CMAKE_MAKE_PROGRAM}
            -P ${CMAKE_CURRENT_SOURCE_DIR}/RunFindTsduck.cmake)
    set_tests_properties(package_find_tsduck PROPERTIES TIMEOUT 90 LABELS package)
endif()

# A missing comment in a header fails the documentation.
if(TARGET docs)
    add_test(NAME package_docs COMMAND ${CMAKE_COMMAND} --build ${CMAKE_BINARY_DIR} --target docs)
    set_tests_properties(package_docs PROPERTIES TIMEOUT 300 LABELS package)
endif()
