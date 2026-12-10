qvn_add_tests(qvn_session_tests
    SOURCES
        error_mapping_tests.cpp
        session_tests.cpp
        stream_registry_tests.cpp
        value_mapping_tests.cpp
    LIBS qvn::session)
