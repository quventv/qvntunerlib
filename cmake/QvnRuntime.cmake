# Names the files TSDuck needs beside an executable.
function(qvn_tsduck_library_files result)
    set(${result} "${TSDuck_RUNTIME_DIR}/tsduck.dll" "${TSDuck_RUNTIME_DIR}/tscore.dll" ${QVN_TSDUCK_CONFIGURATION} PARENT_SCOPE)
endfunction()

# Stages TSDuck beside an executable, without the bridge.
function(qvn_stage_tsduck_libraries target)
    if(NOT WIN32 OR NOT TSDuck_RUNTIME_DIR)
        return()
    endif()
    qvn_tsduck_library_files(files)
    add_custom_target(${target}_tsduck_staged
        COMMAND ${CMAKE_COMMAND} -E make_directory $<TARGET_FILE_DIR:${target}>
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${files} $<TARGET_FILE_DIR:${target}> VERBATIM)
    add_dependencies(${target} ${target}_tsduck_staged)
endfunction()

# Lists the TSDuck bridge and its files.
function(qvn_tsduck_bridge_files result)
    set(files)
    if(TARGET qvn_tsduck_bridge AND (APPLE OR TSDuck_RUNTIME_DIR))
        list(APPEND files $<TARGET_FILE:qvn_tsduck_bridge>)
        if(WIN32)
            qvn_tsduck_library_files(runtime)
            list(APPEND files ${runtime})
        endif()
    elseif(QVN_TSDUCK_BRIDGE_DIR AND APPLE)
        list(APPEND files "${QVN_TSDUCK_BRIDGE_DIR}/${QVN_TSDUCK_BRIDGE_FILE}")
    elseif(QVN_TSDUCK_BRIDGE_DIR)
        file(GLOB configuration CONFIGURE_DEPENDS "${QVN_TSDUCK_BRIDGE_DIR}/tscore.*.names" "${QVN_TSDUCK_BRIDGE_DIR}/tscore.*.xml"
            "${QVN_TSDUCK_BRIDGE_DIR}/tsduck.*.names" "${QVN_TSDUCK_BRIDGE_DIR}/tsduck.*.xml")
        list(APPEND files "${QVN_TSDUCK_BRIDGE_DIR}/qvn_tsduck_bridge.dll" "${QVN_TSDUCK_BRIDGE_DIR}/tsduck.dll"
            "${QVN_TSDUCK_BRIDGE_DIR}/tscore.dll" ${configuration})
    endif()
    set(${result} "${files}" PARENT_SCOPE)
endfunction()

# Copies files next to a target through one target for each folder and kind of file, and runs the copies of a folder one
# after another: two targets of a folder that copy the same file at once fail on Windows.
function(qvn_stage_beside target kind)
    string(SHA1 folder "${CMAKE_CURRENT_BINARY_DIR}")
    string(SUBSTRING "${folder}" 0 10 folder)
    set(runtime_target "qvn_${kind}_runtime_${folder}")
    if(NOT TARGET ${runtime_target})
        add_custom_target(${runtime_target}
            COMMAND ${CMAKE_COMMAND} -E make_directory $<TARGET_FILE_DIR:${target}>
            COMMAND ${CMAKE_COMMAND} -E copy_if_different ${ARGN} $<TARGET_FILE_DIR:${target}> VERBATIM)
        get_property(earlier DIRECTORY PROPERTY QVN_STAGE_TARGET)
        if(earlier)
            add_dependencies(${runtime_target} ${earlier})
        endif()
        set_property(DIRECTORY PROPERTY QVN_STAGE_TARGET ${runtime_target})
    endif()
    add_dependencies(${target} ${runtime_target})
    set(qvn_staged ${runtime_target} PARENT_SCOPE)
endfunction()

# Stages the replaceable decoder beside a host or a native interface test.
function(qvn_stage_tsduck_runtime target)
    if(NOT WIN32 AND NOT APPLE)
        return()
    endif()
    qvn_tsduck_bridge_files(files)
    if(NOT files)
        return()
    endif()
    qvn_stage_beside(${target} tsduck ${files})
    if(TARGET qvn_tsduck_bridge)
        add_dependencies(${qvn_staged} qvn_tsduck_bridge)
    endif()
endfunction()

# Stages and verifies all non-system imports of each MinGW executable.
function(qvn_stage_windows_runtime target)
    if(NOT MINGW)
        return()
    endif()
    get_filename_component(compiler_bin "${CMAKE_OBJDUMP}" DIRECTORY)
    set(search_dirs "${compiler_bin}")
    if(TARGET qvn_libhdhomerun)
        list(APPEND search_dirs "$<TARGET_FILE_DIR:qvn_libhdhomerun>")
    endif()
    set(script "${PROJECT_SOURCE_DIR}/cmake/StageWindowsRuntime.cmake")
    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND ${CMAKE_COMMAND} "-DEXECUTABLE=$<TARGET_FILE:${target}>" "-DOBJDUMP=${CMAKE_OBJDUMP}"
            "-DSEARCH_DIRS=${search_dirs}" -P "${script}" VERBATIM)
    set_property(TARGET ${target} APPEND PROPERTY LINK_DEPENDS "${script}")
    if(BUILD_TESTING AND NOT target STREQUAL "qvntuner")
        add_test(NAME ${target}_runtime_closure COMMAND ${CMAKE_COMMAND}
            "-DEXECUTABLE=$<TARGET_FILE:${target}>" "-DOBJDUMP=${CMAKE_OBJDUMP}"
            "-DSEARCH_DIRS=${search_dirs}" -DVERIFY_ONLY=ON -P "${script}")
        set_tests_properties(${target}_runtime_closure PROPERTIES TIMEOUT 90)
    endif()
endfunction()

# Stages the C API DLL before any executable or test discovery runs.
function(qvn_stage_sentry_runtime target)
    if(WIN32 AND QVN_SENTRY)
        qvn_stage_beside(${target} sentry $<TARGET_FILE:sentry::sentry>)
    endif()
endfunction()

# Lists the SAT>IP bridge and its prebuilt runtime.
function(qvn_satip_bridge_files result)
    set(files)
    if(WIN32 AND NOT MSVC AND QVN_SATIP_BRIDGE_DIR)
        file(GLOB files LIST_DIRECTORIES false CONFIGURE_DEPENDS "${QVN_SATIP_BRIDGE_DIR}/*.dll")
    endif()
    set(${result} "${files}" PARENT_SCOPE)
endfunction()

# Stages the MSVC SAT>IP producer and its exact colocated runtime for MinGW.
function(qvn_stage_satip_runtime target)
    qvn_satip_bridge_files(runtime)
    if(NOT runtime)
        return()
    endif()
    qvn_stage_beside(${target} satip ${runtime})
endfunction()
