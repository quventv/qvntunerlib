add_test(NAME architecture_include_direction COMMAND ${CMAKE_COMMAND}
    "-DSOURCE_ROOT=${PROJECT_SOURCE_DIR}/src" "-DKNOWN=${CMAKE_CURRENT_SOURCE_DIR}/known_crossings.txt"
    -P "${CMAKE_CURRENT_SOURCE_DIR}/IncludeDirection.cmake")
set_tests_properties(architecture_include_direction PROPERTIES TIMEOUT 90)
add_test(NAME architecture_silent_handlers COMMAND ${CMAKE_COMMAND}
    "-DSOURCE_ROOT=${PROJECT_SOURCE_DIR}/src" "-DKNOWN=${CMAKE_CURRENT_SOURCE_DIR}/silent_handlers.txt"
    -P "${CMAKE_CURRENT_SOURCE_DIR}/SilentHandlers.cmake")
set_tests_properties(architecture_silent_handlers PROPERTIES TIMEOUT 90)

# One census per rule; each list only shrinks.
foreach(_rule IN ITEMS comments defaults bare_macros long_functions trailing_returns packet_literals)
    add_test(NAME architecture_census_${_rule} COMMAND ${CMAKE_COMMAND}
        -DCENSUS_RULE=${_rule} "-DPROJECT_ROOT=${PROJECT_SOURCE_DIR}" "-DKNOWN=${CMAKE_CURRENT_SOURCE_DIR}/census_${_rule}.txt"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/Census.cmake")
    set_tests_properties(architecture_census_${_rule} PROPERTIES TIMEOUT 90)
    # The same rule over samples: each finds its own.
    add_test(NAME architecture_census_${_rule}_samples COMMAND ${CMAKE_COMMAND}
        -DCENSUS_RULE=${_rule} "-DPROJECT_ROOT=${CMAKE_CURRENT_SOURCE_DIR}/fixtures" "-DKNOWN=${CMAKE_CURRENT_SOURCE_DIR}/fixtures/known_${_rule}.txt"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/Census.cmake")
    set_tests_properties(architecture_census_${_rule}_samples PROPERTIES TIMEOUT 90)
endforeach()

# The key reader of the clang-tidy gate, over a sample.
find_program(QVN_PWSH pwsh)
if(QVN_PWSH)
    add_test(NAME architecture_clang_tidy_findings COMMAND "${QVN_PWSH}" -NoProfile -File "${CMAKE_CURRENT_SOURCE_DIR}/ClangTidyFindings.Tests.ps1")
    set_tests_properties(architecture_clang_tidy_findings PROPERTIES TIMEOUT 90)
else()
    message(STATUS "architecture_clang_tidy_findings is not registered: pwsh was not found, and the reader of the clang-tidy gate needs it.")
endif()
