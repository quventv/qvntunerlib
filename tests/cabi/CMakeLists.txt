qvn_add_tests(qvn_cabi_tests
    SOURCES
        boundary_tests.cpp
        callback_sink_tests.cpp
        catalog_entries_tests.cpp
        device_entries_tests.cpp
        end_to_end_tests.cpp
        exported_entries_tests.cpp
        options_tests.cpp
        records_tests.cpp
        session_entries_tests.cpp
        snapshot_tests.cpp
        status_tests.cpp
        stream_entries_tests.cpp
        teletext_entries_tests.cpp
        teletext_sink_allocation_tests.cpp
        $<TARGET_OBJECTS:qvn_cabi_objects>
    LIBS qvn::host_library qvn::host_backends qvn::host_persistence qvn::simulated qvn::server)
target_include_directories(qvn_cabi_tests PRIVATE ${PROJECT_SOURCE_DIR}/src ${PROJECT_SOURCE_DIR}/include)

# The header compiles alone as C23 and C++.
add_library(qvn_cabi_header_c23 OBJECT header_c23.c)
set_target_properties(qvn_cabi_header_c23 PROPERTIES C_STANDARD 23 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
add_library(qvn_cabi_header_cxx OBJECT header_cxx.cpp)
set(_header_units qvn_cabi_header_c23 qvn_cabi_header_cxx)
foreach(_unit IN LISTS _header_units)
    target_include_directories(${_unit} PRIVATE ${PROJECT_SOURCE_DIR}/include)
    qvn_target_warnings(${_unit})
endforeach()

# The shared library answers through the C interface.
add_executable(qvn_cabi_shared_smoke shared_smoke.c)
target_link_libraries(qvn_cabi_shared_smoke PRIVATE qvntuner_shared)
set_target_properties(qvn_cabi_shared_smoke PROPERTIES C_STANDARD 23 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/smoke)
qvn_target_warnings(qvn_cabi_shared_smoke)
add_test(NAME cabi_shared_smoke COMMAND qvn_cabi_shared_smoke WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/smoke)
set_tests_properties(cabi_shared_smoke PROPERTIES TIMEOUT 90)
if(WIN32)
    # The program stands apart; the bridge stays beside the library.
    set_tests_properties(cabi_shared_smoke PROPERTIES ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:qvntuner_shared>")
endif()
if(WIN32 OR APPLE)
    target_sources(qvn_cabi_tests PRIVATE module_directory_tests.cpp)
endif()

# Export list, header and library name the same functions.
add_test(NAME cabi_exports_match_header COMMAND ${CMAKE_COMMAND}
    "-DHEADER=${PROJECT_SOURCE_DIR}/include/qvntuner/qvntuner.h" "-DEXPORTS=${PROJECT_SOURCE_DIR}/src/cabi/exports.txt"
    -P "${CMAKE_CURRENT_SOURCE_DIR}/CheckExportList.cmake")
set_tests_properties(cabi_exports_match_header PROPERTIES TIMEOUT 90)
# Statuses of the header: no repeat, no hole.
add_test(NAME cabi_status_numbers COMMAND ${CMAKE_COMMAND}
    "-DHEADER=${PROJECT_SOURCE_DIR}/include/qvntuner/qvntuner.h" -P "${CMAKE_CURRENT_SOURCE_DIR}/CheckStatusNumbers.cmake")
set_tests_properties(cabi_status_numbers PROPERTIES TIMEOUT 90)
if(CMAKE_NM AND NOT MSVC AND NOT WIN32)
    add_test(NAME cabi_exports_match_library COMMAND ${CMAKE_COMMAND}
        "-DLIBRARY=$<TARGET_FILE:qvntuner_shared>" "-DEXPORTS=${PROJECT_SOURCE_DIR}/src/cabi/exports.txt" "-DNM=${CMAKE_NM}" "-DAPPLE=${APPLE}"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/CheckLibraryExports.cmake")
    set_tests_properties(cabi_exports_match_library PROPERTIES TIMEOUT 90)
elseif(MINGW AND CMAKE_OBJDUMP)
    # Only GNU objdump prints the export table in the form the check reads.
    execute_process(COMMAND "${CMAKE_OBJDUMP}" --version OUTPUT_VARIABLE _objdump_version ERROR_QUIET)
    if(_objdump_version MATCHES "GNU objdump")
        add_test(NAME cabi_exports_match_library COMMAND ${CMAKE_COMMAND}
            "-DLIBRARY=$<TARGET_FILE:qvntuner_shared>" "-DEXPORTS=${PROJECT_SOURCE_DIR}/src/cabi/exports.txt" "-DOBJDUMP=${CMAKE_OBJDUMP}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/CheckLibraryExports.cmake")
        set_tests_properties(cabi_exports_match_library PROPERTIES TIMEOUT 90)
    else()
        message(STATUS "cabi_exports_match_library is not registered: ${CMAKE_OBJDUMP} is not GNU objdump.")
    endif()
else()
    message(STATUS "cabi_exports_match_library is not registered: no tool lists the exports of a library on this toolchain.")
endif()