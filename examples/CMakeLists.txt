# Each example is one program over the public interface.
set(_examples channels chosen_carriers find_channel guide guide_refresh guide_window logo now_and_next plans scan signal stream_to_file)
# The host tests run the command line of every example.
set_property(GLOBAL PROPERTY qvn_examples "${_examples}")
foreach(_example IN LISTS _examples)
    set(_target qvn_example_${_example})
    add_executable(${_target} ${_example}.cpp)
    set_target_properties(${_target} PROPERTIES OUTPUT_NAME qvntuner-${_example})
    target_link_libraries(${_target} PRIVATE qvn::host_library qvn::server qvn::session)
    qvn_target_warnings(${_target})
    qvn_stage_tsduck_runtime(${_target})
    qvn_stage_satip_runtime(${_target})
    if(WIN32 AND TARGET qvn_libhdhomerun)
        add_custom_command(TARGET ${_target} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:qvn_libhdhomerun> $<TARGET_FILE_DIR:${_target}>)
    endif()
endforeach()