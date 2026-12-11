# Adds the test executable of one module: its cases, the shared support, and discovery by CTest.
function(qvn_add_tests name)
    cmake_parse_arguments(PARSE_ARGV 1 arg "SERIAL" "" "SOURCES;LIBS")
    add_executable(${name} ${arg_SOURCES} ${PROJECT_SOURCE_DIR}/tests/support/no_dialogs.cpp)
    target_include_directories(${name} PRIVATE ${PROJECT_SOURCE_DIR}/tests/support)
    target_link_libraries(${name} PRIVATE ${arg_LIBS} Catch2::Catch2WithMain)
    qvn_target_warnings(${name})
    qvn_stage_windows_runtime(${name})
    set(properties TIMEOUT 90)
    # SERIAL keeps other tests from running beside these, as a port they must bind has to stay free.
    if(arg_SERIAL)
        list(APPEND properties RUN_SERIAL TRUE)
    endif()
    # Tags become labels that a runner can leave out.
    catch_discover_tests(${name} PROPERTIES ${properties} DISCOVERY_MODE PRE_TEST ADD_TAGS_AS_LABELS)
endfunction()
