# Installs the libraries, headers and files to find them.
include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
include(QvnPackageClosure)

set(QVN_INSTALL_CMAKEDIR ${CMAKE_INSTALL_LIBDIR}/cmake/qvntuner)

# The C++ interface is delivered as archives.
qvn_link_closure("qvn_host_library;qvn_server" qvn_sdk_libraries)
qvn_hide_source_includes("${qvn_sdk_libraries}")
qvn_refuse_tree_paths("${qvn_sdk_libraries}")
qvn_dependency_lines("${qvn_sdk_libraries}" QVN_PACKAGE_DEPENDENCIES QVN_PACKAGE_NAMES)

add_library(qvntuner_sdk INTERFACE)
target_link_libraries(qvntuner_sdk INTERFACE qvn_host_library)
target_include_directories(qvntuner_sdk INTERFACE $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include> $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
target_compile_features(qvntuner_sdk INTERFACE cxx_std_23)
set_target_properties(qvntuner_sdk PROPERTIES EXPORT_NAME qvntuner)

add_library(qvntuner_server INTERFACE)
target_link_libraries(qvntuner_server INTERFACE qvntuner_sdk qvn_server)
set_target_properties(qvntuner_server PROPERTIES EXPORT_NAME server)

set_target_properties(qvntuner_shared PROPERTIES EXPORT_NAME c_api)

install(TARGETS ${qvn_sdk_libraries} qvntuner_sdk qvntuner_server qvntuner_shared EXPORT qvntunerTargets
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
# Where the bridges go; a program copies them beside itself.
if(WIN32)
    set(QVN_BRIDGE_INSTALL_DIR ${CMAKE_INSTALL_BINDIR})
else()
    set(QVN_BRIDGE_INSTALL_DIR ${CMAKE_INSTALL_LIBDIR})
endif()
# The staged files, which keep the bridge search path.
set(qvn_bridge_files)
if(WIN32 OR APPLE)
    qvn_tsduck_bridge_files(tsduck_bridge_files)
    list(APPEND qvn_bridge_files ${tsduck_bridge_files})
    if(TARGET qvn_satip_bridge)
        list(APPEND qvn_bridge_files $<TARGET_FILE:qvn_satip_bridge>)
    else()
        qvn_satip_bridge_files(satip_bridge_files)
        list(APPEND qvn_bridge_files ${satip_bridge_files})
    endif()
    if(qvn_bridge_files)
        install(FILES ${qvn_bridge_files} DESTINATION ${QVN_BRIDGE_INSTALL_DIR})
    endif()
endif()
# The DLLs the installed library imports go beside it.
if(MINGW)
    get_filename_component(qvn_compiler_bin "${CMAKE_OBJDUMP}" DIRECTORY)
    set(qvn_runtime_folders "${qvn_compiler_bin}")
    if(TARGET qvn_libhdhomerun)
        list(APPEND qvn_runtime_folders "$<TARGET_FILE_DIR:qvn_libhdhomerun>")
    endif()
    install(CODE "set(QVN_STAGE_EXECUTABLE \"\$ENV{DESTDIR}\${CMAKE_INSTALL_PREFIX}/${CMAKE_INSTALL_BINDIR}/$<TARGET_FILE_NAME:qvntuner_shared>\")")
    install(CODE "set(QVN_STAGE_OBJDUMP \"${CMAKE_OBJDUMP}\")")
    install(CODE "set(QVN_STAGE_SEARCH_DIRS \"${qvn_runtime_folders}\")")
    install(CODE "set(QVN_STAGE_SCRIPT \"${PROJECT_SOURCE_DIR}/cmake/StageWindowsRuntime.cmake\")")
    install(SCRIPT ${PROJECT_SOURCE_DIR}/cmake/InstallWindowsRuntime.cmake)
endif()
# The configuration names the files a program copies.
set(qvn_bridge_names)
foreach(file IN LISTS qvn_bridge_files)
    if(file MATCHES "^\\$<TARGET_FILE:([A-Za-z0-9_]+)>$")
        list(APPEND qvn_bridge_names "$<TARGET_FILE_NAME:${CMAKE_MATCH_1}>")
    else()
        get_filename_component(name "${file}" NAME)
        list(APPEND qvn_bridge_names "${name}")
    endif()
endforeach()
file(GENERATE OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/qvntunerBridges.cmake
    CONTENT "set(qvntuner_BRIDGE_NAMES \"${qvn_bridge_names}\")\n")

# The shared library finds its neighbours.
if(APPLE)
    set(QVN_ORIGIN "@loader_path")
elseif(UNIX)
    set(QVN_ORIGIN "$ORIGIN")
endif()
if(QVN_ORIGIN)
    set_target_properties(qvntuner_shared PROPERTIES INSTALL_RPATH "${QVN_ORIGIN}" INSTALL_RPATH_USE_LINK_PATH ON)
endif()
# The module finding TSDuck goes beside the configuration.
if("TSDuck" IN_LIST QVN_PACKAGE_NAMES)
    install(FILES ${PROJECT_SOURCE_DIR}/cmake/FindTSDuck.cmake DESTINATION ${QVN_INSTALL_CMAKEDIR}/modules)
endif()
install(DIRECTORY ${PROJECT_SOURCE_DIR}/include/qvntuner DESTINATION ${CMAKE_INSTALL_INCLUDEDIR} FILES_MATCHING PATTERN "*.hpp" PATTERN "*.h")
install(EXPORT qvntunerTargets NAMESPACE qvntuner:: DESTINATION ${QVN_INSTALL_CMAKEDIR})

configure_package_config_file(${PROJECT_SOURCE_DIR}/cmake/qvntunerConfig.cmake.in ${CMAKE_CURRENT_BINARY_DIR}/qvntunerConfig.cmake
    INSTALL_DESTINATION ${QVN_INSTALL_CMAKEDIR} PATH_VARS QVN_BRIDGE_INSTALL_DIR)
write_basic_package_version_file(${CMAKE_CURRENT_BINARY_DIR}/qvntunerConfigVersion.cmake VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/qvntunerConfig.cmake ${CMAKE_CURRENT_BINARY_DIR}/qvntunerConfigVersion.cmake
    ${CMAKE_CURRENT_BINARY_DIR}/qvntunerBridges.cmake DESTINATION ${QVN_INSTALL_CMAKEDIR})

# The file finds the prefix from its own place.
set(QVN_PKGCONFIG_DIR ${CMAKE_INSTALL_LIBDIR}/pkgconfig)
file(RELATIVE_PATH QVN_PKGCONFIG_TO_PREFIX ${CMAKE_BINARY_DIR}/${QVN_PKGCONFIG_DIR} ${CMAKE_BINARY_DIR})
configure_file(${PROJECT_SOURCE_DIR}/cmake/qvntuner.pc.in ${CMAKE_CURRENT_BINARY_DIR}/qvntuner.pc @ONLY)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/qvntuner.pc DESTINATION ${QVN_PKGCONFIG_DIR})