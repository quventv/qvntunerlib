add_library(qvn_application STATIC
    band_plan_registry.cpp
    cached_device_probe.cpp
    carrier_grammar.cpp
    channel_grid.cpp
    channel_numbering.cpp
    component_filter.cpp
    component_pick.cpp
    device_passport.cpp
    device_passport_documents.cpp
    device_directory.cpp
    device_quirks.cpp
    device_roster.cpp
    device_selection.cpp
    grid_band_plans.cpp
    logo_archive.cpp
    guide_assembler.cpp
    guide_checkpoint.cpp
    guide_now.cpp
    guide_refresh_job.cpp
    guide_saver.cpp
    guide_store.cpp
    lineup.cpp
    lineup_assembler.cpp
    lineup_carriers.cpp
    lineup_guide.cpp
    listener_lifecycle.cpp
    multiplex_sharing.cpp
    network_clock.cpp
    packet_fan_out.cpp
    recording_book.cpp
    plan_options.cpp
    programme_map.cpp
    psi_section_reader.cpp
    scan_job.cpp
    scan_use_case.cpp
    sharing_guide_tuners.cpp
    signal_probe.cpp
    stream_classifier.cpp
    teletext/data_unit_reader.cpp
    teletext/page_assembler.cpp
    teletext/lineup_teletext_pids.cpp
    teletext/page_cache.cpp
    teletext/page_renderer.cpp
    teletext/pes_reader.cpp
    teletext/page_lookup.cpp
    teletext/subtitle_extractor.cpp
    teletext/subtitle_follower.cpp
    teletext/teletext_decoder.cpp
    teletext/teletext_sessions.cpp
    topology_passport_probe.cpp
    tuned_channel_streams.cpp
    tuner_usage.cpp)
add_library(qvn::application ALIAS qvn_application)
target_include_directories(qvn_application PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
find_package(nlohmann_json CONFIG REQUIRED)
target_link_libraries(qvn_application PUBLIC qvn::domain PRIVATE nlohmann_json::nlohmann_json)
qvn_target_warnings(qvn_application)
