qvn_add_tests(qvn_application_tests
    SOURCES
        band_plan_registry_tests.cpp
        carrier_grammar_tests.cpp
        channel_grid_tests.cpp
        channel_numbering_tests.cpp
        decimal_text_tests.cpp
        device_passport_tests.cpp
        handled_exception_tests.cpp
        guide_assembler_tests.cpp
        guide_store_tests.cpp
        lineup_assembler_tests.cpp
        lineup_origin_tests.cpp
        multiplex_identity_tests.cpp
        multiplex_sharing_tests.cpp
        native_status_map_tests.cpp
        packet_fan_out_tests.cpp
        plan_options_tests.cpp
        rate_window_tests.cpp
        reception_watch_tests.cpp
        text_encoding_tests.cpp
        scan_job_tests.cpp
        scan_use_case_tests.cpp
        slow_consumer_tests.cpp
        tuned_channel_streams_tests.cpp
    LIBS qvn::application)
# Replaces the global allocation functions to count the allocations of a case.
target_sources(qvn_application_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests/support/allocation_counter.cpp)
