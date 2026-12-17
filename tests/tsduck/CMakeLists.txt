if(NOT TARGET qvn::tsduck)
    return()
endif()
if(NOT (WIN32 OR APPLE) OR TARGET qvn_tsduck_native)
    # An imported target is seen only from the folder that found it.
    find_package(TSDuck 3.45 REQUIRED)
    find_package(Catch2 3.16 CONFIG REQUIRED)

    add_executable(qvn_tsduck_tests
        ../../src/session/backend_catalogue.cpp
        ../support/no_dialogs.cpp
        dvb_time_tests.cpp
        event_descriptor_reader_tests.cpp
        event_reader_tests.cpp
        event_wire_tests.cpp
        pending_details_tests.cpp
        reception_tests.cpp
        failure_map_tests.cpp
        listed_tuners_tests.cpp
        live_acquisition_tests.cpp
        nit_carrier_tests.cpp
        nit_gap_tests.cpp
        platform_lifetime_tests.cpp
        scan_clock_tests.cpp
        service_details_tests.cpp
        session_tests.cpp
        service_filter_tests.cpp
        service_wire_tests.cpp
        stream_component_reader_tests.cpp
        ts_file_tests.cpp)
    if(TARGET qvn_tsduck_native)
        set(_native qvn_tsduck_native)
    else()
        set(_native qvn::tsduck)
    endif()
    find_package(nlohmann_json CONFIG REQUIRED)
    target_link_libraries(qvn_tsduck_tests PRIVATE ${_native} TSDuck::tsduck Catch2::Catch2WithMain nlohmann_json::nlohmann_json)
    target_compile_definitions(qvn_tsduck_tests PRIVATE QVN_CONTRACT_DIR="${PROJECT_SOURCE_DIR}/tests/contract")
    if(MSVC)
        # TSDuck's headers are not clean at /W4.
        target_compile_options(qvn_tsduck_tests PRIVATE /W3 /WX /permissive- /utf-8)
    else()
        qvn_target_warnings(qvn_tsduck_tests)
    endif()
    if(WIN32)
        add_custom_command(TARGET qvn_tsduck_tests POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different "${TSDuck_RUNTIME_DIR}/tsduck.dll" "${TSDuck_RUNTIME_DIR}/tscore.dll"
                ${QVN_TSDUCK_CONFIGURATION} $<TARGET_FILE_DIR:qvn_tsduck_tests>)
    endif()

    include(Catch)
    # The label selects the cases that need TSDuck itself, the only ones a bridge compiler runs.
    catch_discover_tests(qvn_tsduck_tests PROPERTIES TIMEOUT 60 LABELS tsduck DISCOVERY_MODE PRE_TEST)
    add_test(NAME tuner_probe_argument_validation COMMAND ${CMAKE_COMMAND}
        -DPROBE=$<TARGET_FILE:qvn_tuner_probe> -P ${CMAKE_CURRENT_SOURCE_DIR}/probe_arguments.cmake)
    set_tests_properties(tuner_probe_argument_validation PROPERTIES TIMEOUT 45 LABELS tsduck)
endif()

if(WIN32 OR APPLE)
    find_package(spdlog CONFIG REQUIRED)
    # The failure map names no TSDuck type: the host compiles it too.
    add_executable(qvn_tsduck_proxy_tests proxy_tests.cpp failure_map_tests.cpp ../support/no_dialogs.cpp)
    find_package(nlohmann_json CONFIG REQUIRED)
    target_link_libraries(qvn_tsduck_proxy_tests PRIVATE qvn::tsduck Catch2::Catch2WithMain spdlog::spdlog nlohmann_json::nlohmann_json)
    target_compile_definitions(qvn_tsduck_proxy_tests PRIVATE QVN_CONTRACT_DIR="${PROJECT_SOURCE_DIR}/tests/contract")
    qvn_target_warnings(qvn_tsduck_proxy_tests)
    if(TARGET qvn_tsduck_bridge)
        set(_bridge_dir "$<TARGET_FILE_DIR:qvn_tsduck_bridge>")
        add_dependencies(qvn_tsduck_proxy_tests qvn_tsduck_bridge)
        if(WIN32)
            set(_bridge_runtime "${TSDuck_RUNTIME_DIR}/tsduck.dll" "${TSDuck_RUNTIME_DIR}/tscore.dll" ${QVN_TSDUCK_CONFIGURATION})
        endif()
    elseif(QVN_TSDUCK_BRIDGE_DIR)
        set(_bridge_dir "${QVN_TSDUCK_BRIDGE_DIR}")
        file(GLOB _bridge_configuration "${_bridge_dir}/tscore.*.names" "${_bridge_dir}/tscore.*.xml"
            "${_bridge_dir}/tsduck.*.names" "${_bridge_dir}/tsduck.*.xml")
        if(WIN32)
            set(_bridge_runtime "${_bridge_dir}/tsduck.dll" "${_bridge_dir}/tscore.dll" ${_bridge_configuration})
        endif()
    endif()
    if(_bridge_dir)
        set_property(TARGET qvn_tsduck_proxy_tests APPEND PROPERTY LINK_DEPENDS "${_bridge_dir}/${QVN_TSDUCK_BRIDGE_FILE}")
        target_compile_definitions(qvn_tsduck_proxy_tests PRIVATE QVN_TSDUCK_BRIDGE_AVAILABLE)
        add_custom_command(TARGET qvn_tsduck_proxy_tests POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different "${_bridge_dir}/${QVN_TSDUCK_BRIDGE_FILE}"
                ${_bridge_runtime} $<TARGET_FILE_DIR:qvn_tsduck_proxy_tests>)
    endif()
    include(Catch)
    qvn_stage_windows_runtime(qvn_tsduck_proxy_tests)
    catch_discover_tests(qvn_tsduck_proxy_tests PROPERTIES TIMEOUT 90 DISCOVERY_MODE PRE_TEST)

    foreach(_kind absent incompatible old_minor)
        set(_refusal qvn_tsduck_${_kind}_tests)
        add_executable(${_refusal} proxy_refusal_tests.cpp ../support/no_dialogs.cpp)
        target_link_libraries(${_refusal} PRIVATE qvn::tsduck Catch2::Catch2WithMain spdlog::spdlog)
        qvn_target_warnings(${_refusal})
        target_compile_definitions(${_refusal} PRIVATE QVN_TD_BRIDGE_FILE="${QVN_TSDUCK_BRIDGE_FILE}")
        set_target_properties(${_refusal} PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/${_kind}")
        qvn_stage_windows_runtime(${_refusal})
        catch_discover_tests(${_refusal} TEST_PREFIX "${_kind}: " PROPERTIES TIMEOUT 90 DISCOVERY_MODE PRE_TEST)
    endforeach()
    set(_fake_prefix "")
    if(APPLE)
        set(_fake_prefix "lib")
    endif()
    add_library(qvn_tsduck_incompatible_bridge SHARED incompatible_bridge.cpp)
    target_include_directories(qvn_tsduck_incompatible_bridge PRIVATE ${PROJECT_SOURCE_DIR}/src)
    target_compile_definitions(qvn_tsduck_incompatible_bridge PRIVATE QVN_TD_EXPORT)
    set_target_properties(qvn_tsduck_incompatible_bridge PROPERTIES PREFIX "${_fake_prefix}" OUTPUT_NAME qvn_tsduck_bridge
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/incompatible"
        LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/incompatible")
    target_compile_definitions(qvn_tsduck_incompatible_tests PRIVATE QVN_TD_WRONG_VERSION)
    add_dependencies(qvn_tsduck_incompatible_tests qvn_tsduck_incompatible_bridge)

    add_library(qvn_tsduck_old_minor_bridge SHARED old_minor_bridge.cpp)
    target_include_directories(qvn_tsduck_old_minor_bridge PRIVATE ${PROJECT_SOURCE_DIR}/src)
    target_compile_definitions(qvn_tsduck_old_minor_bridge PRIVATE QVN_TD_EXPORT)
    set_target_properties(qvn_tsduck_old_minor_bridge PROPERTIES PREFIX "${_fake_prefix}" OUTPUT_NAME qvn_tsduck_bridge
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/old_minor" ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/old_minor"
        LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/old_minor")
    target_compile_definitions(qvn_tsduck_old_minor_tests PRIVATE QVN_TD_OLD_MINOR)
    add_dependencies(qvn_tsduck_old_minor_tests qvn_tsduck_old_minor_bridge)

    # A bridge that acts out a script proves the proxy without a tuner.
    add_executable(qvn_tsduck_scripted_tests scripted_proxy_tests.cpp ../support/no_dialogs.cpp)
    target_link_libraries(qvn_tsduck_scripted_tests PRIVATE qvn::tsduck Catch2::Catch2WithMain spdlog::spdlog)
    qvn_target_warnings(qvn_tsduck_scripted_tests)
    set_target_properties(qvn_tsduck_scripted_tests PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/scripted")
    qvn_stage_windows_runtime(qvn_tsduck_scripted_tests)
    add_library(qvn_tsduck_scripted_bridge SHARED scripted_bridge.cpp)
    target_include_directories(qvn_tsduck_scripted_bridge PRIVATE ${PROJECT_SOURCE_DIR}/src)
    target_compile_definitions(qvn_tsduck_scripted_bridge PRIVATE QVN_TD_EXPORT)
    qvn_target_warnings(qvn_tsduck_scripted_bridge)
    set_target_properties(qvn_tsduck_scripted_bridge PROPERTIES PREFIX "${_fake_prefix}" OUTPUT_NAME qvn_tsduck_bridge
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/scripted" ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/scripted"
        LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/scripted")
    add_dependencies(qvn_tsduck_scripted_tests qvn_tsduck_scripted_bridge)
    catch_discover_tests(qvn_tsduck_scripted_tests PROPERTIES TIMEOUT 90 DISCOVERY_MODE PRE_TEST)
    if(TARGET qvn_tsduck_bridge)
        add_executable(qvn_tsduck_abi_tests abi_tests.cpp ../support/no_dialogs.cpp)
        target_link_libraries(qvn_tsduck_abi_tests PRIVATE qvn_tsduck_bridge qvn::application Catch2::Catch2WithMain)
        qvn_target_warnings(qvn_tsduck_abi_tests)
        target_compile_definitions(qvn_tsduck_abi_tests PRIVATE QVN_SOURCE_COMMIT="${QVN_SOURCE_COMMIT}")
        add_custom_command(TARGET qvn_tsduck_abi_tests POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:qvn_tsduck_bridge>"
                ${_bridge_runtime} $<TARGET_FILE_DIR:qvn_tsduck_abi_tests>)
        catch_discover_tests(qvn_tsduck_abi_tests PROPERTIES TIMEOUT 90 DISCOVERY_MODE PRE_TEST)
    endif()
endif()
