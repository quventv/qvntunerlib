find_package(nlohmann_json CONFIG REQUIRED)

qvn_add_tests(qvn_delivery_tests
    SOURCES
        deadline_stream_tests.cpp
        guide_documents_tests.cpp
        guide_refresh_routes_tests.cpp
        json_reply_tests.cpp
        logo_routes_tests.cpp
        plan_routes_tests.cpp
        token_gate_tests.cpp
        guide_routes_tests.cpp
        device_passport_cases_tests.cpp
        device_passport_documents_tests.cpp
        server_sent_events_tests.cpp
        device_routes_tests.cpp
        hdhomerun_discovery_cases_tests.cpp
        hdhomerun_discovery_responder_tests.cpp
        hdhomerun_discovery_tests.cpp
        hdhomerun_documents_tests.cpp
        hdhomerun_frontend_tests.cpp
        native_api_cases_tests.cpp
        native_api_frontend_tests.cpp
        native_rig_tests.cpp
        recording_lease_frontend_tests.cpp
        scan_request_documents_tests.cpp
        seat_limit_tests.cpp
        teletext_cases_tests.cpp
        teletext_documents_tests.cpp
        teletext_feeds_tests.cpp
        teletext_routes_tests.cpp
        service_documents_tests.cpp
        service_routes_tests.cpp
        tuner_routes_tests.cpp
    LIBS qvn::delivery nlohmann_json::nlohmann_json)
target_compile_definitions(qvn_delivery_tests PRIVATE QVN_CONTRACT_DIR="${PROJECT_SOURCE_DIR}/tests/contract" QVN_DOCS_DIR="${PROJECT_SOURCE_DIR}/docs")

if(TARGET qvn::tsduck)
    target_sources(qvn_delivery_tests PRIVATE auto_stream_table_change_tests.cpp)
    target_link_libraries(qvn_delivery_tests PRIVATE qvn::tsduck)
    qvn_stage_tsduck_runtime(qvn_delivery_tests)
endif()
