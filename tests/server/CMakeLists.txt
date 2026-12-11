find_package(nlohmann_json CONFIG REQUIRED)

qvn_add_tests(qvn_server_tests
    SOURCES
        composition_tests.cpp
        event_routes_tests.cpp
        server_tests.cpp
        start_requirements_tests.cpp
        teletext_services_tests.cpp
    LIBS qvn::server nlohmann_json::nlohmann_json)
target_compile_definitions(qvn_server_tests PRIVATE QVN_CONTRACT_DIR="${PROJECT_SOURCE_DIR}/tests/contract")
target_include_directories(qvn_server_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests)
if(TARGET qvn::satip)
    target_link_libraries(qvn_server_tests PRIVATE qvn::satip)
endif()
target_compile_definitions(qvn_server_tests PRIVATE QVN_NATIVE_API_DOC="${PROJECT_SOURCE_DIR}/docs/native-api.md")
qvn_stage_satip_runtime(qvn_server_tests)