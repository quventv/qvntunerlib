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
string(REPLACE ";" "|" consumer_arguments "${consumer_arguments}")
string(REPLACE ";" "|" package_table "${QVN_PACKAGE_OF_NAMESPACE}")

add_test(NAME package_consumer
    COMMAND ${CMAKE_COMMAND}
        -DBUILD_DIR=${CMAKE_BINARY_DIR}
        -DWORK=${CMAKE_CURRENT_BINARY_DIR}/consumer
        -DSOURCE=${CMAKE_CURRENT_SOURCE_DIR}/consumer
        -DCONFIG=$<CONFIG>
        -DVERSION=${PROJECT_VERSION}
        -DARGUMENTS=${consumer_arguments}
        "-DTABLE=${package_table}"
        -DGENERATOR=${CMAKE_GENERATOR}
        -DMAKE_PROGRAM=${CMAKE_MAKE_PROGRAM}
        -DC_COMPILER=${CMAKE_C_COMPILER}
        -DCXX_COMPILER=${CMAKE_CXX_COMPILER}
        -P ${CMAKE_CURRENT_SOURCE_DIR}/RunConsumer.cmake)
set_tests_properties(package_consumer PROPERTIES TIMEOUT 600 LABELS package)

# A missing comment in a header fails the documentation.
if(TARGET docs)
    add_test(NAME package_docs COMMAND ${CMAKE_COMMAND} --build ${CMAKE_BINARY_DIR} --target docs)
    set_tests_properties(package_docs PROPERTIES TIMEOUT 300 LABELS package)
endif()