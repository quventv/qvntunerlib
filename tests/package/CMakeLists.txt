# Projects outside the tree use the installed package.
add_test(NAME package_consumer
    COMMAND ${CMAKE_COMMAND}
        -DBUILD_DIR=${CMAKE_BINARY_DIR}
        -DWORK=${CMAKE_CURRENT_BINARY_DIR}/consumer
        -DSOURCE=${CMAKE_CURRENT_SOURCE_DIR}/consumer
        -DCONFIG=$<CONFIG>
        -DVERSION=${PROJECT_VERSION}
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