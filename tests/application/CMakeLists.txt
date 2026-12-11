find_package(nlohmann_json CONFIG REQUIRED)

qvn_add_tests(qvn_application_tests
    SOURCES
        band_plan_registry_tests.cpp
        cached_device_probe_tests.cpp
        carrier_grammar_tests.cpp
        channel_grid_tests.cpp
        channel_number_tests.cpp
        channel_numbering_tests.cpp
        decimal_text_tests.cpp
        hex_text_tests.cpp
        logo_archive_tests.cpp
        sha256_tests.cpp
        device_passport_tests.cpp
        device_directory_tests.cpp
        device_quirks_tests.cpp
        device_roster_tests.cpp
        device_selection_tests.cpp
        native_diagnostic_text_tests.cpp
        handled_exception_tests.cpp
        diagnostics_tests.cpp
        drop_report_tests.cpp
        event_dispatcher_tests.cpp
        guide_assembler_tests.cpp
        guide_checkpoint_tests.cpp
        guide_saver_tests.cpp
        guide_now_tests.cpp
        guide_refresh_job_tests.cpp
        guide_refresh_sources_tests.cpp
        guide_store_tests.cpp
        lineup_assembler_tests.cpp
        lineup_origin_tests.cpp
        listener_lifecycle_tests.cpp
        multiplex_identity_tests.cpp
        restarted_work_tests.cpp
        multiplex_sharing_tests.cpp
        network_clock_tests.cpp
        wall_clock_tests.cpp
        native_carrier_wire_tests.cpp
        native_status_map_tests.cpp
        packet_fan_out_tests.cpp
        plan_options_tests.cpp
        probe_sharing_tests.cpp
        rate_window_tests.cpp
        reception_watch_tests.cpp
        recording_leases_tests.cpp
        requester_tests.cpp
        teletext_assembler_tests.cpp
        teletext_cache_tests.cpp
        teletext_character_sets_tests.cpp
        teletext_coding_tests.cpp
        teletext_decoder_tests.cpp
        teletext_reader_tests.cpp
        teletext_render_tests.cpp
        teletext_sessions_tests.cpp
        teletext_subtitle_tests.cpp
        pts_tests.cpp
        recency_index_tests.cpp
        use_count_tests.cpp
        text_encoding_tests.cpp
        scan_control_tests.cpp
        scan_job_tests.cpp
        scan_use_case_tests.cpp
        signal_probe_tests.cpp
        silent_diagnostics_tests.cpp
        slow_consumer_tests.cpp
        steady_clock_tests.cpp
        stream_counters_tests.cpp
        lineup_teletext_pids_tests.cpp
        topology_passport_probe_tests.cpp
        unavailable_device_probe_tests.cpp
        tuned_channel_streams_tests.cpp
    LIBS qvn::application)
target_link_libraries(qvn_application_tests PRIVATE nlohmann_json::nlohmann_json)
target_compile_definitions(qvn_application_tests PRIVATE QVN_CONTRACT_DIR="${PROJECT_SOURCE_DIR}/tests/contract")
# Counts the allocations of a case.
target_sources(qvn_application_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests/support/allocation_counter.cpp)
