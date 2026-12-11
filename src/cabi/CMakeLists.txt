# The C interface: a shared library exporting only qvntuner.h.
include(GNUInstallDirs)
add_library(qvn_cabi_objects OBJECT
    boundary.cpp
    callback_sink.cpp
    entries_catalog.cpp
    entries_core.cpp
    entries_devices.cpp
    entries_events.cpp
    entries_guide.cpp
    entries_server.cpp
    entries_session.cpp
    entries_snapshots.cpp
    entries_stream.cpp
    entries_teletext.cpp
    event_records.cpp
    log_relay.cpp
    open_options_reader.cpp
    options_reader.cpp
    passport_text.cpp
    records.cpp
    server_options_reader.cpp
    statuses.cpp
    teletext_records.cpp
    teletext_sink.cpp
    value_codes.cpp)
target_include_directories(qvn_cabi_objects PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/.. ${PROJECT_SOURCE_DIR}/include)
target_compile_definitions(qvn_cabi_objects PRIVATE QVN_BUILDING_SHARED)
target_link_libraries(qvn_cabi_objects PRIVATE qvn::host_library qvn::server qvn::delivery)
set_target_properties(qvn_cabi_objects PROPERTIES CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON POSITION_INDEPENDENT_CODE ON)
qvn_target_warnings(qvn_cabi_objects)

# The header states the major number once.
file(STRINGS ${PROJECT_SOURCE_DIR}/include/qvntuner/qvntuner.h _abi_major_line REGEX "^#define QVN_ABI_MAJOR [0-9]+$")
string(REGEX REPLACE "^.* ([0-9]+)$" "\\1" QVN_ABI_MAJOR "${_abi_major_line}")
if(NOT QVN_ABI_MAJOR MATCHES "^[0-9]+$")
    message(FATAL_ERROR "qvntuner.h does not state QVN_ABI_MAJOR on a line of its own.")
endif()

# The export list is versioned and checked by a test.
set(QVN_CABI_EXPORTS ${CMAKE_CURRENT_SOURCE_DIR}/exports.txt)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${QVN_CABI_EXPORTS})
file(STRINGS ${QVN_CABI_EXPORTS} _exported_names REGEX "^qvn_")
if(NOT _exported_names)
    message(FATAL_ERROR "${QVN_CABI_EXPORTS} names no function.")
endif()

add_library(qvntuner_shared SHARED $<TARGET_OBJECTS:qvn_cabi_objects>)
add_library(qvn::c_api ALIAS qvntuner_shared)
target_include_directories(qvntuner_shared PUBLIC $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include> $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
target_link_libraries(qvntuner_shared PRIVATE qvn::host_library qvn::server qvn::delivery)
set_target_properties(qvntuner_shared PROPERTIES OUTPUT_NAME qvntuner VERSION ${PROJECT_VERSION} SOVERSION ${QVN_ABI_MAJOR}
    LINKER_LANGUAGE CXX CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON POSITION_INDEPENDENT_CODE ON)
if(WIN32)
    target_compile_definitions(qvntuner_shared INTERFACE QVN_SHARED)
elseif(APPLE)
    list(TRANSFORM _exported_names PREPEND "_" OUTPUT_VARIABLE _macos_names)
    list(JOIN _macos_names "\n" _macos_list)
    file(GENERATE OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/qvntuner.exports CONTENT "${_macos_list}\n")
    target_link_options(qvntuner_shared PRIVATE "LINKER:-exported_symbols_list,${CMAKE_CURRENT_BINARY_DIR}/qvntuner.exports")
else()
    list(JOIN _exported_names ";\n    " _linux_list)
    file(GENERATE OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/qvntuner.version CONTENT "{\n  global:\n    ${_linux_list};\n  local:\n    *;\n};\n")
    target_link_options(qvntuner_shared PRIVATE "LINKER:--version-script=${CMAKE_CURRENT_BINARY_DIR}/qvntuner.version" "LINKER:--exclude-libs,ALL")
endif()
qvn_stage_tsduck_runtime(qvntuner_shared)
qvn_stage_satip_runtime(qvntuner_shared)
qvn_stage_windows_runtime(qvntuner_shared)
if(WIN32 AND TARGET qvn_libhdhomerun)
    add_custom_command(TARGET qvntuner_shared POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:qvn_libhdhomerun> $<TARGET_FILE_DIR:qvntuner_shared>)
endif()

# The C example also proves the header compiles.
add_executable(qvn_example_c ${PROJECT_SOURCE_DIR}/examples/c/list_channels.c)
target_link_libraries(qvn_example_c PRIVATE qvntuner_shared)
set_target_properties(qvn_example_c PROPERTIES C_STANDARD 23 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF OUTPUT_NAME qvn_list_channels)
qvn_target_warnings(qvn_example_c)
if(WIN32)
    add_custom_command(TARGET qvn_example_c POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:qvntuner_shared> $<TARGET_FILE_DIR:qvn_example_c>)
endif()
qvn_stage_tsduck_runtime(qvn_example_c)

add_executable(qvn_example_c_plans ${PROJECT_SOURCE_DIR}/examples/c/list_plans.c)
target_link_libraries(qvn_example_c_plans PRIVATE qvntuner_shared)
set_target_properties(qvn_example_c_plans PROPERTIES C_STANDARD 23 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF OUTPUT_NAME qvn_list_plans)
qvn_target_warnings(qvn_example_c_plans)
if(WIN32)
    add_custom_command(TARGET qvn_example_c_plans POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:qvntuner_shared> $<TARGET_FILE_DIR:qvn_example_c_plans>)
endif()
qvn_stage_tsduck_runtime(qvn_example_c_plans)
qvn_stage_satip_runtime(qvn_example_c)
qvn_stage_windows_runtime(qvn_example_c)