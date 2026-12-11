# Processes a binary of tests is split into by Catch2 sharding; 1 keeps one CTest entry for each case.
set(QVN_TEST_SHARDS 1 CACHE STRING "Shards of cases for each test binary; 1 keeps one entry for each case")
set(QVN_SHARD_TIMEOUT 600 CACHE STRING "Seconds a shard of cases may run")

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
    # With shards a binary runs in a few processes of its own cases, each sharing what its cases build once, instead of one
    # process for each case; a case that needs a process of its own is tagged [isolated] or [multicast] and keeps its own entry.
    if(QVN_TEST_SHARDS GREATER 1 AND NOT arg_SERIAL)
        math(EXPR last_shard "${QVN_TEST_SHARDS} - 1")
        foreach(shard RANGE ${last_shard})
            add_test(NAME ${name}.shard${shard}
                COMMAND ${name} "~[isolated]~[multicast]" --shard-count ${QVN_TEST_SHARDS} --shard-index ${shard})
            set_tests_properties(${name}.shard${shard} PROPERTIES TIMEOUT ${QVN_SHARD_TIMEOUT} LABELS "shard")
        endforeach()
        catch_discover_tests(${name} TEST_SPEC "[isolated],[multicast]" PROPERTIES ${properties} DISCOVERY_MODE PRE_TEST ADD_TAGS_AS_LABELS)
        return()
    endif()
    # Tags become labels that a runner can leave out.
    catch_discover_tests(${name} PROPERTIES ${properties} DISCOVERY_MODE PRE_TEST ADD_TAGS_AS_LABELS)
endfunction()
