qvn_add_tests(qvn_example_options_tests
    SOURCES example_options_tests.cpp
    LIBS qvn::host_library qvn::server qvn::session)
target_include_directories(qvn_example_options_tests PRIVATE ${PROJECT_SOURCE_DIR}/examples)
