qvn_add_tests(qvn_host_tests
    SOURCES built_in_backends_tests.cpp device_choice_tests.cpp host_options_tests.cpp host_lifecycle_tests.cpp service_management_tests.cpp initial_scan_tests.cpp file_guide_persistence_tests.cpp guide_snapshot_codec_tests.cpp file_lineup_persistence_tests.cpp file_logo_storage_tests.cpp log_failure_notice_tests.cpp logger_diagnostics_tests.cpp native_stream_diagnostic_tests.cpp repeat_log_sink_tests.cpp scratch_path_tests.cpp snapshot_log_tests.cpp stop_deadline_tests.cpp platform_device_probe_tests.cpp atomic_snapshot_file_tests.cpp owned_cached_probe_tests.cpp owned_quirked_probe_tests.cpp refusal_log_level_tests.cpp
    LIBS qvn::host_options qvn::host_backends qvn::host_lifecycle qvn::host_persistence qvn::host_logging qvn::host_probe)
qvn_add_tests(qvn_host_library_tests
    SERIAL
    SOURCES backend_catalog_tests.cpp session_opener_tests.cpp library_logger_tests.cpp
    LIBS qvn::host_library qvn::host_backends qvn::host_persistence)
qvn_stage_tsduck_runtime(qvn_host_library_tests)
qvn_stage_satip_runtime(qvn_host_library_tests)
if(WIN32 AND TARGET qvn_libhdhomerun)
    add_custom_command(TARGET qvn_host_library_tests POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:qvn_libhdhomerun> $<TARGET_FILE_DIR:qvn_host_library_tests>)
endif()
qvn_add_tests(qvn_host_services_tests
    SERIAL
    SOURCES guide_keeper_tests.cpp first_guide_refresh_tests.cpp
    LIBS qvn::host_services qvn::host_persistence)
target_include_directories(qvn_host_services_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests)
qvn_stage_tsduck_runtime(qvn_host_services_tests)
qvn_stage_satip_runtime(qvn_host_services_tests)
if(WIN32 AND TARGET qvn_libhdhomerun)
    add_custom_command(TARGET qvn_host_services_tests POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:qvn_libhdhomerun> $<TARGET_FILE_DIR:qvn_host_services_tests>)
endif()
qvn_stage_tsduck_runtime(qvn_host_tests)
qvn_stage_satip_runtime(qvn_host_tests)
if(WIN32 AND TARGET qvn_libhdhomerun)
    add_custom_command(TARGET qvn_host_tests POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:qvn_libhdhomerun> $<TARGET_FILE_DIR:qvn_host_tests>)
endif()
if(QVN_SENTRY)
    target_sources(qvn_host_tests PRIVATE sentry_telemetry_tests.cpp)
    target_compile_definitions(qvn_host_tests PRIVATE QVN_VERSION="${QVN_VERSION}" QVN_SOURCE_COMMIT="${QVN_SOURCE_COMMIT}")
    target_link_libraries(qvn_host_tests PRIVATE qvn::host_sentry)
    qvn_stage_sentry_runtime(qvn_host_tests)
endif()
# The host started with arguments that end it quickly.
add_test(NAME host_process_cases COMMAND ${CMAKE_COMMAND} -DHOST=$<TARGET_FILE:qvntuner>
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/process_cases -P ${CMAKE_CURRENT_SOURCE_DIR}/RunHostCases.cmake)
set_tests_properties(host_process_cases PROPERTIES TIMEOUT 90)
# Each example answers --help and refuses an unreadable command line.
if(TARGET qvn_example_scan)
    set(_qvn_example_files)
    get_property(_listed_examples GLOBAL PROPERTY qvn_examples)
    foreach(_example IN LISTS _listed_examples)
        list(APPEND _qvn_example_files $<TARGET_FILE:qvn_example_${_example}>)
    endforeach()
    list(JOIN _qvn_example_files "|" _qvn_example_joined)
    add_test(NAME examples_help COMMAND ${CMAKE_COMMAND} "-DPROGRAMS=${_qvn_example_joined}" -P ${CMAKE_CURRENT_SOURCE_DIR}/RunExampleHelp.cmake)
    set_tests_properties(examples_help PROPERTIES TIMEOUT 60)
    add_test(NAME examples_unknown_option COMMAND ${CMAKE_COMMAND} "-DPROGRAMS=${_qvn_example_joined}" -P ${CMAKE_CURRENT_SOURCE_DIR}/RunExampleOptions.cmake)
    set_tests_properties(examples_unknown_option PROPERTIES TIMEOUT 60)
endif()
find_program(QVN_HOST_POWERSHELL NAMES pwsh)
if(QVN_HOST_POWERSHELL)
    # The Windows test runner leaves only the system folders on PATH; without git the checkout cases fail, not the configure.
    find_package(Git)
    set(_qvn_git_argument)
    if(GIT_FOUND)
        set(_qvn_git_argument -Git ${GIT_EXECUTABLE})
    endif()
    add_test(NAME qvn_package_contract COMMAND ${QVN_HOST_POWERSHELL} -NoProfile -File
        ${PROJECT_SOURCE_DIR}/tests/packaging/native_package_contract_tests.ps1
        -Module ${PROJECT_SOURCE_DIR}/cmake/NativePackageContracts.psm1 -Work ${CMAKE_CURRENT_BINARY_DIR} ${_qvn_git_argument})
    set_tests_properties(qvn_package_contract PROPERTIES TIMEOUT 90)
    add_executable(qvn_argument_recorder ${PROJECT_SOURCE_DIR}/tests/packaging/argument_recorder.cpp)
    if(MSVC)
        # getenv is read once, before the program writes anything.
        target_compile_definitions(qvn_argument_recorder PRIVATE _CRT_SECURE_NO_WARNINGS)
    endif()
    qvn_target_warnings(qvn_argument_recorder)
    qvn_stage_windows_runtime(qvn_argument_recorder)
    add_test(NAME qvn_safe_runner_leaves_out_multicast COMMAND ${QVN_HOST_POWERSHELL} -NoProfile -File
        ${PROJECT_SOURCE_DIR}/tests/packaging/safe_native_tests_contract.ps1
        -Runner ${PROJECT_SOURCE_DIR}/cmake/Invoke-SafeNativeTests.ps1 -Recorder $<TARGET_FILE:qvn_argument_recorder>
        -Work ${CMAKE_CURRENT_BINARY_DIR})
    set_tests_properties(qvn_safe_runner_leaves_out_multicast PROPERTIES TIMEOUT 90)
endif()
# Proves the contracts of the Linux builder scripts.
find_program(QVN_HOST_BASH NAMES bash)
find_program(QVN_HOST_GIT NAMES git)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND QVN_HOST_BASH AND QVN_HOST_GIT)
    set(_qvn_builder_environment "QVN_PRESET=unset:;QVN_INCREMENTAL=unset:;QVN_PARALLEL_RUNS=unset:;QVN_BUILD_CACHE=unset:;QVN_TSDUCK_SOURCE=unset:")
    add_test(NAME qvn_jammy_builder_contract COMMAND ${QVN_HOST_BASH}
        ${PROJECT_SOURCE_DIR}/tests/packaging/jammy_builder_contract_tests.sh ${PROJECT_SOURCE_DIR}/cmake/ci/jammy-build-contract.sh)
    set_tests_properties(qvn_jammy_builder_contract PROPERTIES TIMEOUT 90 ENVIRONMENT_MODIFICATION "${_qvn_builder_environment}")
    # Status 77 means a dirty checkout, which is skipped.
    add_test(NAME qvn_builder_exit_status COMMAND ${QVN_HOST_BASH} ${PROJECT_SOURCE_DIR}/cmake/ci/test-build-exit-status.sh)
    set_tests_properties(qvn_builder_exit_status PROPERTIES TIMEOUT 90 SKIP_RETURN_CODE 77 ENVIRONMENT_MODIFICATION "${_qvn_builder_environment}")
endif()
if(WIN32 AND "$ENV{CI}" STREQUAL "true" AND TARGET qvn::tsduck)
    if(NOT QVN_HOST_TSP OR NOT EXISTS "${QVN_HOST_TSP}" OR NOT QVN_HOST_POWERSHELL)
        message(FATAL_ERROR "Windows CI requires an explicit fork tsp executable and PowerShell for the child process fixture")
    endif()
endif()
find_program(QVN_HOST_TSP NAMES tsp HINTS "$ENV{ProgramFiles}/TSDuck/bin")
if(WIN32 AND QVN_HOST_POWERSHELL AND QVN_HOST_TSP AND TARGET qvn::tsduck)
    add_executable(qvn_host_break_probe console_break_probe.cpp)
    qvn_target_warnings(qvn_host_break_probe)
    qvn_stage_windows_runtime(qvn_host_break_probe)
    add_library(qvn_host_wrong_bridge SHARED wrong_bridge.cpp)
    qvn_target_warnings(qvn_host_wrong_bridge)
    add_test(NAME qvn_host_child_process
        COMMAND ${QVN_HOST_POWERSHELL} -NoProfile -File ${CMAKE_CURRENT_SOURCE_DIR}/child-process.ps1
            -Executable $<TARGET_FILE:qvntuner> -Tsp ${QVN_HOST_TSP}
            -Table ${PROJECT_SOURCE_DIR}/proofs/macos-tsduck/tests/tables/sdt.xml -Work ${CMAKE_CURRENT_BINARY_DIR}
            -ConsoleBreakProbe $<TARGET_FILE:qvn_host_break_probe> -WrongBridge $<TARGET_FILE:qvn_host_wrong_bridge>)
    set_tests_properties(qvn_host_child_process PROPERTIES TIMEOUT 90)
endif()

# The Windows-only console and ABI fixtures stay out; a host without a bridge has no recording backend.
if(APPLE AND QVN_HOST_POWERSHELL AND QVN_HOST_TSP AND (TARGET qvn_tsduck_bridge OR QVN_TSDUCK_BRIDGE_DIR))
    add_test(NAME qvn_host_child_process
        COMMAND ${QVN_HOST_POWERSHELL} -NoProfile -File ${CMAKE_CURRENT_SOURCE_DIR}/child-process.ps1
            -Executable $<TARGET_FILE:qvntuner> -Tsp ${QVN_HOST_TSP}
            -Table ${PROJECT_SOURCE_DIR}/proofs/macos-tsduck/tests/tables/sdt.xml -Work ${CMAKE_CURRENT_BINARY_DIR})
    set_tests_properties(qvn_host_child_process PROPERTIES TIMEOUT 90)
endif()

if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND QVN_HOST_POWERSHELL AND QVN_HOST_TSP AND TARGET qvn::tsduck)
    add_test(NAME qvn_host_systemd_process
        COMMAND ${QVN_HOST_POWERSHELL} -NoProfile -File ${CMAKE_CURRENT_SOURCE_DIR}/systemd-process.ps1
            -Executable $<TARGET_FILE:qvntuner> -Tsp ${QVN_HOST_TSP}
            -Table ${PROJECT_SOURCE_DIR}/proofs/macos-tsduck/tests/tables/sdt.xml)
    set_tests_properties(qvn_host_systemd_process PROPERTIES TIMEOUT 90)
endif()
if(MINGW AND NOT TEST qvntuner_runtime_closure)
    get_filename_component(compiler_bin "${CMAKE_OBJDUMP}" DIRECTORY)
    add_test(NAME qvntuner_runtime_closure COMMAND ${CMAKE_COMMAND}
        "-DEXECUTABLE=$<TARGET_FILE:qvntuner>" "-DOBJDUMP=${CMAKE_OBJDUMP}"
        "-DSEARCH_DIRS=${compiler_bin}" -DVERIFY_ONLY=ON -P "${PROJECT_SOURCE_DIR}/cmake/StageWindowsRuntime.cmake")
    set_tests_properties(qvntuner_runtime_closure PROPERTIES TIMEOUT 90)
endif()

# The program states the version the build states, suffix included.
string(REPLACE "." "[.]" _qvn_version_pattern "${QVN_VERSION}")
add_test(NAME qvn_host_prints_the_stated_version COMMAND qvntuner --version)
set_tests_properties(qvn_host_prints_the_stated_version PROPERTIES PASS_REGULAR_EXPRESSION "^qvntuner ${_qvn_version_pattern}\n" TIMEOUT 30)
add_test(NAME qvn_version_suffix_is_checked COMMAND ${CMAKE_COMMAND} -P ${CMAKE_CURRENT_SOURCE_DIR}/CheckVersionSuffix.cmake)
set_tests_properties(qvn_version_suffix_is_checked PROPERTIES TIMEOUT 60)
add_test(NAME qvn_macos_build_leaves_out_multicast COMMAND ${CMAKE_COMMAND} "-DSCRIPT=${PROJECT_SOURCE_DIR}/cmake/ci/build-macos.sh"
    -P ${CMAKE_CURRENT_SOURCE_DIR}/CheckMacosTestRun.cmake)
set_tests_properties(qvn_macos_build_leaves_out_multicast PROPERTIES TIMEOUT 30)
foreach(_builder IN ITEMS build-macos.sh build-linux-jammy.sh build-windows.ps1)
    get_filename_component(_name "${_builder}" NAME_WE)
    add_test(NAME qvn_${_name}_clears_a_kept_suffix COMMAND ${CMAKE_COMMAND} "-DSCRIPT=${PROJECT_SOURCE_DIR}/cmake/ci/${_builder}"
        -P ${CMAKE_CURRENT_SOURCE_DIR}/CheckVersionSuffixArgument.cmake)
    set_tests_properties(qvn_${_name}_clears_a_kept_suffix PROPERTIES TIMEOUT 30)
endforeach()

if(QVN_HOST_BASH AND NOT WIN32)
    add_test(NAME qvn_macos_build_passes_the_suffix COMMAND ${QVN_HOST_BASH} ${CMAKE_CURRENT_SOURCE_DIR}/macos_suffix_contract_tests.sh
        ${PROJECT_SOURCE_DIR}/cmake/ci/build-macos.sh)
    set_tests_properties(qvn_macos_build_passes_the_suffix PROPERTIES TIMEOUT 60)
endif()

if(APPLE)
    find_program(QVN_BASH bash)
    if(QVN_BASH)
        add_test(NAME qvn_macos_architecture_check_needs_a_binary COMMAND ${CMAKE_COMMAND} "-DBASH=${QVN_BASH}"
            "-DSCRIPT=${PROJECT_SOURCE_DIR}/cmake/ci/require-macos-architecture.sh" "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/macos_architecture"
            "-DBINARY=$<TARGET_FILE:qvntuner>"
            -P ${CMAKE_CURRENT_SOURCE_DIR}/CheckMacosArchitecture.cmake)
        set_tests_properties(qvn_macos_architecture_check_needs_a_binary PROPERTIES TIMEOUT 30)
    endif()
endif()
