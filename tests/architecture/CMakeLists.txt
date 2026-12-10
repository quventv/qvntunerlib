add_test(NAME architecture_include_direction COMMAND ${CMAKE_COMMAND}
    "-DSOURCE_ROOT=${PROJECT_SOURCE_DIR}/src" "-DKNOWN=${CMAKE_CURRENT_SOURCE_DIR}/known_crossings.txt"
    -P "${CMAKE_CURRENT_SOURCE_DIR}/IncludeDirection.cmake")
set_tests_properties(architecture_include_direction PROPERTIES TIMEOUT 90)
add_test(NAME architecture_public_headers COMMAND ${CMAKE_COMMAND}
    "-DINCLUDE_ROOT=${PROJECT_SOURCE_DIR}/include" -P "${CMAKE_CURRENT_SOURCE_DIR}/PublicHeaders.cmake")
set_tests_properties(architecture_public_headers PROPERTIES TIMEOUT 90)
add_test(NAME architecture_silent_handlers COMMAND ${CMAKE_COMMAND}
    "-DSOURCE_ROOT=${PROJECT_SOURCE_DIR}/src" "-DKNOWN=${CMAKE_CURRENT_SOURCE_DIR}/silent_handlers.txt"
    -P "${CMAKE_CURRENT_SOURCE_DIR}/SilentHandlers.cmake")
set_tests_properties(architecture_silent_handlers PROPERTIES TIMEOUT 90)
