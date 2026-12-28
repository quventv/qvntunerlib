add_test(NAME architecture_include_direction COMMAND ${CMAKE_COMMAND}
    "-DSOURCE_ROOT=${PROJECT_SOURCE_DIR}/src" "-DKNOWN=${CMAKE_CURRENT_SOURCE_DIR}/known_crossings.txt"
    -P "${CMAKE_CURRENT_SOURCE_DIR}/IncludeDirection.cmake")
set_tests_properties(architecture_include_direction PROPERTIES TIMEOUT 90)
add_test(NAME architecture_public_headers COMMAND ${CMAKE_COMMAND}
    "-DINCLUDE_ROOT=${PROJECT_SOURCE_DIR}/include" -P "${CMAKE_CURRENT_SOURCE_DIR}/PublicHeaders.cmake")
set_tests_properties(architecture_public_headers PROPERTIES TIMEOUT 90)
add_test(NAME architecture_surface_parity COMMAND ${CMAKE_COMMAND}
    "-DROOT=${PROJECT_SOURCE_DIR}" "-DTABLE=${CMAKE_CURRENT_SOURCE_DIR}/surface_parity.txt"
    -P "${CMAKE_CURRENT_SOURCE_DIR}/SurfaceParity.cmake")
set_tests_properties(architecture_surface_parity PROPERTIES TIMEOUT 90)
add_test(NAME architecture_error_table COMMAND ${CMAKE_COMMAND}
    "-DERROR_HEADER=${PROJECT_SOURCE_DIR}/include/qvntuner/error.hpp" "-DC_HEADER=${PROJECT_SOURCE_DIR}/include/qvntuner/qvntuner.h"
    "-DTABLE=${PROJECT_SOURCE_DIR}/docs/api-stability.md" -P "${CMAKE_CURRENT_SOURCE_DIR}/ErrorTable.cmake")
set_tests_properties(architecture_error_table PROPERTIES TIMEOUT 90)
add_test(NAME architecture_silent_handlers COMMAND ${CMAKE_COMMAND}
    "-DSOURCE_ROOT=${PROJECT_SOURCE_DIR}/src" "-DKNOWN=${CMAKE_CURRENT_SOURCE_DIR}/silent_handlers.txt"
    -P "${CMAKE_CURRENT_SOURCE_DIR}/SilentHandlers.cmake")
set_tests_properties(architecture_silent_handlers PROPERTIES TIMEOUT 90)

add_test(NAME architecture_bridge_codes COMMAND ${CMAKE_COMMAND}
    "-DSOURCE_ROOT=${PROJECT_SOURCE_DIR}/src" -P "${CMAKE_CURRENT_SOURCE_DIR}/BridgeCodes.cmake")
set_tests_properties(architecture_bridge_codes PROPERTIES TIMEOUT 90)
# TSDuck's error sentences, where its source is present.
set(_qvn_tsduck_fork "$ENV{QVN_TSDUCK_SOURCE}")
if(NOT _qvn_tsduck_fork)
    set(_qvn_tsduck_fork "${PROJECT_SOURCE_DIR}/build/tsduck-fork")
endif()
if(EXISTS "${_qvn_tsduck_fork}/.git")
    # A test may run on a path without git.
    find_program(QVN_HOST_GIT NAMES git)
    add_test(NAME architecture_tsduck_sentences COMMAND ${CMAKE_COMMAND}
        "-DPROJECT_ROOT=${PROJECT_SOURCE_DIR}" "-DFORK=${_qvn_tsduck_fork}" "-Dgit_program=${QVN_HOST_GIT}"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/TsduckSentences.cmake")
    set_tests_properties(architecture_tsduck_sentences PROPERTIES TIMEOUT 90)
endif()

add_test(NAME architecture_coverage_layers COMMAND ${CMAKE_COMMAND} "-DPROJECT_ROOT=${PROJECT_SOURCE_DIR}"
    -P "${CMAKE_CURRENT_SOURCE_DIR}/CoverageLayers.cmake")
set_tests_properties(architecture_coverage_layers PROPERTIES TIMEOUT 90)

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

# Each public header is compiled alone.
file(GLOB _qvn_public_headers CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/include/qvntuner/*.hpp")
set(_qvn_header_units)
foreach(_header IN LISTS _qvn_public_headers)
    get_filename_component(_name "${_header}" NAME_WE)
    set(_unit "${CMAKE_CURRENT_BINARY_DIR}/header_${_name}.cpp")
    file(GENERATE OUTPUT "${_unit}" CONTENT "#include \"qvntuner/${_name}.hpp\"\n")
    list(APPEND _qvn_header_units "${_unit}")
endforeach()
add_library(qvn_public_header_units OBJECT ${_qvn_header_units})
target_include_directories(qvn_public_header_units PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_compile_features(qvn_public_header_units PRIVATE cxx_std_23)
qvn_target_warnings(qvn_public_header_units)

# The key reader of the clang-tidy gate, over a sample.
find_program(QVN_PWSH pwsh)
if(QVN_PWSH)
    add_test(NAME architecture_clang_tidy_findings COMMAND "${QVN_PWSH}" -NoProfile -File "${CMAKE_CURRENT_SOURCE_DIR}/ClangTidyFindings.Tests.ps1")
    set_tests_properties(architecture_clang_tidy_findings PROPERTIES TIMEOUT 90)
else()
    message(STATUS "architecture_clang_tidy_findings is not registered: pwsh was not found, and the reader of the clang-tidy gate needs it.")
endif()
