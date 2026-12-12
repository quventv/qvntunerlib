find_package(nlohmann_json CONFIG REQUIRED)

qvn_add_tests(qvn_session_tests
    SOURCES
        activity_tests.cpp
        activity_watcher_tests.cpp
        backend_catalogue_tests.cpp
        component_selection_tests.cpp
        device_identity_tests.cpp
        error_mapping_tests.cpp
        event_wake_tests.cpp
        event_policy_tests.cpp
        fault_boundary_tests.cpp
        scan_pause_tests.cpp
        scan_request_tests.cpp
        session_facade_tests.cpp
        session_tests.cpp
        stream_registry_tests.cpp
        stream_relay_tests.cpp
        teletext_subscription_tests.cpp
        typed_sink_tests.cpp
        value_mapping_tests.cpp
        vocabulary_tests.cpp
    LIBS qvn::session nlohmann_json::nlohmann_json)
target_compile_definitions(qvn_session_tests PRIVATE QVN_CONTRACT_DIR="${PROJECT_SOURCE_DIR}/tests/contract")
