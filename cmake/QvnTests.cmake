# Shards a test binary is split into; 1 keeps one entry per case.
set(QVN_TEST_SHARDS 1 CACHE STRING "Shards of cases for each test binary; 1 keeps one entry for each case")
set(QVN_SHARD_TIMEOUT 600 CACHE STRING "Seconds a shard of cases may run")
set(QVN_CASE_TIMEOUT 90 CACHE STRING "Seconds a case that runs alone may run")
set(QVN_TEST_SEED 1 CACHE STRING "Seed of the random order of the cases, one for every shard so that the shards stay disjoint")
foreach(option QVN_TEST_SHARDS QVN_SHARD_TIMEOUT QVN_CASE_TIMEOUT QVN_TEST_SEED)
    if(NOT "${${option}}" MATCHES "^[1-9][0-9]*$")
        message(FATAL_ERROR "${option} is a whole number of one or more, not \"${${option}}\".")
    endif()
endforeach()

# Adds the test executable of one module with its cases.
function(qvn_add_tests name)
    cmake_parse_arguments(PARSE_ARGV 1 arg "SERIAL" "" "SOURCES;LIBS")
    add_executable(${name} ${arg_SOURCES} ${PROJECT_SOURCE_DIR}/tests/support/no_dialogs.cpp)
    target_include_directories(${name} PRIVATE ${PROJECT_SOURCE_DIR}/tests/support)
    target_link_libraries(${name} PRIVATE ${arg_LIBS} Catch2::Catch2WithMain)
    qvn_target_warnings(${name})
    qvn_stage_windows_runtime(${name})
    set(properties TIMEOUT ${QVN_CASE_TIMEOUT})
    # SERIAL keeps other tests from running beside these.
    if(arg_SERIAL)
        list(APPEND properties RUN_SERIAL TRUE)
    endif()
    # Shards share one process per slice of cases.
    # A case tagged [isolated] or [multicast] keeps a process of its own.
    if(QVN_TEST_SHARDS GREATER 1 AND NOT arg_SERIAL)
        math(EXPR last_shard "${QVN_TEST_SHARDS} - 1")
        foreach(shard RANGE ${last_shard})
            add_test(NAME ${name}.shard${shard}
                COMMAND ${name} "~[isolated]~[multicast]" --allow-running-no-tests --rng-seed ${QVN_TEST_SEED} --shard-count ${QVN_TEST_SHARDS} --shard-index ${shard})
            set_tests_properties(${name}.shard${shard} PROPERTIES TIMEOUT ${QVN_SHARD_TIMEOUT} LABELS "shard")
        endforeach()
        catch_discover_tests(${name} TEST_SPEC "[isolated]~[.],[multicast]~[.]" PROPERTIES ${properties} DISCOVERY_MODE PRE_TEST ADD_TAGS_AS_LABELS)
        return()
    endif()
    # Tags become labels that a runner can leave out.
    catch_discover_tests(${name} PROPERTIES ${properties} DISCOVERY_MODE PRE_TEST ADD_TAGS_AS_LABELS)
endfunction()
