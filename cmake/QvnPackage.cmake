# Installs the libraries, headers and files to find them.
include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

set(QVN_INSTALL_CMAKEDIR ${CMAKE_INSTALL_LIBDIR}/cmake/qvntuner)
# The package of each namespace; update only this list.
set(QVN_PACKAGE_OF_NAMESPACE
    "spdlog=spdlog CONFIG"
    "nlohmann_json=nlohmann_json CONFIG"
    "httplib=httplib CONFIG"
    "unofficial=unofficial-live555 CONFIG"
    "Threads=Threads"
    "TSDuck=TSDuck 3.45")

# Gives the link items a library carries into an export.
function(qvn_exported_items library result)
    get_target_property(type ${library} TYPE)
    set(items)
    get_target_property(interface ${library} INTERFACE_LINK_LIBRARIES)
    if(interface)
        list(APPEND items ${interface})
    endif()
    if(type STREQUAL "STATIC_LIBRARY")
        get_target_property(own ${library} LINK_LIBRARIES)
        if(own)
            list(APPEND items ${own})
        endif()
    endif()
    set(${result} "${items}" PARENT_SCOPE)
endfunction()

# Collects the project libraries a library links.
function(qvn_link_closure root result)
    set(pending ${root})
    set(seen)
    while(pending)
        list(POP_FRONT pending current)
        if(current IN_LIST seen)
            continue()
        endif()
        list(APPEND seen ${current})
        qvn_exported_items(${current} items)
        string(REGEX MATCHALL "qvn(::|_)[A-Za-z0-9_]+" names "${items}")
        foreach(name IN LISTS names)
            if(NOT TARGET ${name})
                continue()
            endif()
            get_target_property(real ${name} ALIASED_TARGET)
            if(real)
                set(name ${real})
            endif()
            list(APPEND pending ${name})
        endforeach()
    endwhile()
    set(${result} ${seen} PARENT_SCOPE)
endfunction()

# Writes find_dependency lines and lists the packages.
function(qvn_dependency_lines libraries lines_result names_result)
    set(lines)
    set(names)
    foreach(library IN LISTS libraries)
        qvn_exported_items(${library} items)
        string(REGEX MATCHALL "[A-Za-z0-9_]+::[A-Za-z0-9_]+" imported "${items}")
        foreach(name IN LISTS imported)
            string(REGEX REPLACE "::.*" "" space "${name}")
            if(NOT space STREQUAL "qvn" AND NOT space STREQUAL "qvntuner")
                set(found FALSE)
                foreach(entry IN LISTS QVN_PACKAGE_OF_NAMESPACE)
                    if(entry MATCHES "^${space}=(.*)$")
                        set(arguments "${CMAKE_MATCH_1}")
                        list(APPEND lines "find_dependency(${arguments})")
                        string(REGEX REPLACE " .*" "" package "${arguments}")
                        list(APPEND names ${package})
                        set(found TRUE)
                    endif()
                endforeach()
                if(NOT found)
                    message(FATAL_ERROR "${library} links ${name}, and no package is named for ${space}::.")
                endif()
            endif()
        endforeach()
    endforeach()
    list(REMOVE_DUPLICATES lines)
    list(REMOVE_DUPLICATES names)
    list(JOIN lines "\n" text)
    set(${lines_result} "${text}" PARENT_SCOPE)
    set(${names_result} "${names}" PARENT_SCOPE)
endfunction()

# Keeps source and build folders out of installed include paths.
function(qvn_hide_source_includes libraries)
    foreach(library IN LISTS libraries)
        foreach(property IN ITEMS INTERFACE_INCLUDE_DIRECTORIES INTERFACE_SYSTEM_INCLUDE_DIRECTORIES)
            get_target_property(folders ${library} ${property})
            if(folders)
                set(wrapped)
                foreach(folder IN LISTS folders)
                    if(folder MATCHES "^\\$<")
                        list(APPEND wrapped "${folder}")
                    else()
                        list(APPEND wrapped "$<BUILD_INTERFACE:${folder}>")
                    endif()
                endforeach()
                set_property(TARGET ${library} PROPERTY ${property} "${wrapped}")
            endif()
        endforeach()
    endforeach()
endfunction()

# Stops the configuration at a tree path in an install.
function(qvn_refuse_tree_paths libraries)
    set(properties INTERFACE_INCLUDE_DIRECTORIES INTERFACE_SYSTEM_INCLUDE_DIRECTORIES INTERFACE_LINK_DIRECTORIES
        INTERFACE_LINK_LIBRARIES INTERFACE_COMPILE_DEFINITIONS INTERFACE_COMPILE_OPTIONS INTERFACE_LINK_OPTIONS INTERFACE_SOURCES)
    foreach(library IN LISTS libraries)
        foreach(property IN LISTS properties)
            get_target_property(items ${library} ${property})
            if(items)
                string(REGEX REPLACE "\\$<BUILD_INTERFACE:[^>]*>" "" kept "${items}")
                string(FIND "${kept}" "${PROJECT_SOURCE_DIR}" in_source)
                string(FIND "${kept}" "${PROJECT_BINARY_DIR}" in_build)
                if(NOT in_source EQUAL -1 OR NOT in_build EQUAL -1)
                    message(FATAL_ERROR "${library} would install a path of the tree in ${property}: ${items}")
                endif()
            endif()
        endforeach()
    endforeach()
endfunction()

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
if(WIN32 OR APPLE)
    qvn_tsduck_bridge_files(tsduck_bridge_files)
    if(tsduck_bridge_files)
        install(FILES ${tsduck_bridge_files} DESTINATION ${QVN_BRIDGE_INSTALL_DIR})
    endif()
    if(TARGET qvn_satip_bridge)
        install(TARGETS qvn_satip_bridge RUNTIME DESTINATION ${QVN_BRIDGE_INSTALL_DIR} LIBRARY DESTINATION ${QVN_BRIDGE_INSTALL_DIR})
    elseif(WIN32 AND QVN_SATIP_BRIDGE_DIR)
        file(GLOB satip_bridge_files LIST_DIRECTORIES false "${QVN_SATIP_BRIDGE_DIR}/*.dll")
        install(FILES ${satip_bridge_files} DESTINATION ${QVN_BRIDGE_INSTALL_DIR})
    endif()
endif()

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
    DESTINATION ${QVN_INSTALL_CMAKEDIR})

# The file finds the prefix from its own place.
set(QVN_PKGCONFIG_DIR ${CMAKE_INSTALL_LIBDIR}/pkgconfig)
file(RELATIVE_PATH QVN_PKGCONFIG_TO_PREFIX ${CMAKE_BINARY_DIR}/${QVN_PKGCONFIG_DIR} ${CMAKE_BINARY_DIR})
configure_file(${PROJECT_SOURCE_DIR}/cmake/qvntuner.pc.in ${CMAKE_CURRENT_BINARY_DIR}/qvntuner.pc @ONLY)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/qvntuner.pc DESTINATION ${QVN_PKGCONFIG_DIR})