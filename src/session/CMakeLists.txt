find_package(spdlog CONFIG REQUIRED)

add_library(qvn_session STATIC
    activity.cpp
    activity_watcher.cpp
    backend_catalogue.cpp
    channel_identity.cpp
    channel_stream.cpp
    component_selection.cpp
    error_mapping.cpp
    recording_lease.cpp
    fault_boundary.cpp
    scan_pause.cpp
    scan_request.cpp
    session.cpp
    teletext_address.cpp
    teletext_events.cpp
    session_access.cpp
    session_observation.cpp
    session_scans.cpp
    session_streams.cpp
    session_state.cpp
    stream_registry.cpp
    subscription.cpp
    value_mapping.cpp
    version.cpp)
add_library(qvn::session ALIAS qvn_session)
target_include_directories(qvn_session PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/.. ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(qvn_session PUBLIC qvn::application spdlog::spdlog)
target_compile_definitions(qvn_session PRIVATE QVN_VERSION="${QVN_VERSION}")
qvn_target_warnings(qvn_session)
