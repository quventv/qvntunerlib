# Installs the libraries, headers and files to find them.
include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

set(QVN_INSTALL_CMAKEDIR ${CMAKE_INSTALL_LIBDIR}/cmake/qvntuner)
# The package of each namespace the archives link.
set(QVN_PACKAGE_OF_NAMESPACE
    "spdlog=spdlog CONFIG"
    "nlohmann_json=nlohmann_json CONFIG"
    "httplib=httplib CONFIG"
    "unofficial=unofficial-live555 CONFIG"
    "Threads=Threads")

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
        foreach(property IN ITEMS LINK_LIBRARIES INTERFACE_LINK_LIBRARIES)
            get_target_property(items ${current} ${property})
            if(NOT items)
                continue()
            endif()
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
        endforeach()
    endwhile()
    set(${result} ${seen} PARENT_SCOPE)
endfunction()

# Writes a find_dependency line for each package.
function(qvn_dependency_lines libraries result)
    set(lines)
    foreach(library IN LISTS libraries)
        foreach(property IN ITEMS LINK_LIBRARIES INTERFACE_LINK_LIBRARIES)
            get_target_property(items ${library} ${property})
            if(items)
                string(REGEX MATCHALL "[A-Za-z0-9_]+::[A-Za-z0-9_]+" imported "${items}")
                foreach(name IN LISTS imported)
                    string(REGEX REPLACE "::.*" "" space "${name}")
                    if(NOT space STREQUAL "qvn" AND NOT space STREQUAL "qvntuner")
                        set(found FALSE)
                        foreach(entry IN LISTS QVN_PACKAGE_OF_NAMESPACE)
                            if(entry MATCHES "^${space}=(.*)$")
                                list(APPEND lines "find_dependency(${CMAKE_MATCH_1})")
                                set(found TRUE)
                            endif()
                        endforeach()
                        if(NOT found)
                            message(FATAL_ERROR "${library} links ${name}, and no package is named for ${space}::.")
                        endif()
                    endif()
                endforeach()
            endif()
        endforeach()
    endforeach()
    list(REMOVE_DUPLICATES lines)
    list(JOIN lines "\n" text)
    set(${result} "${text}" PARENT_SCOPE)
endfunction()

# Keeps source folders out of installed include paths.
function(qvn_hide_source_includes libraries)
    foreach(library IN LISTS libraries)
        get_target_property(folders ${library} INTERFACE_INCLUDE_DIRECTORIES)
        if(folders)
            set(wrapped)
            foreach(folder IN LISTS folders)
                if(folder MATCHES "^\\$<")
                    list(APPEND wrapped "${folder}")
                else()
                    list(APPEND wrapped "$<BUILD_INTERFACE:${folder}>")
                endif()
            endforeach()
            set_property(TARGET ${library} PROPERTY INTERFACE_INCLUDE_DIRECTORIES "${wrapped}")
        endif()
    endforeach()
endfunction()

# The C++ interface is delivered as archives.
qvn_link_closure("qvn_host_library;qvn_server" qvn_sdk_libraries)
qvn_hide_source_includes("${qvn_sdk_libraries}")
qvn_dependency_lines("${qvn_sdk_libraries}" QVN_PACKAGE_DEPENDENCIES)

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
foreach(bridge IN ITEMS qvn_tsduck_bridge qvn_satip_bridge)
    if(TARGET ${bridge})
        install(TARGETS ${bridge} RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR} LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR})
    endif()
endforeach()
install(DIRECTORY ${PROJECT_SOURCE_DIR}/include/qvntuner DESTINATION ${CMAKE_INSTALL_INCLUDEDIR} FILES_MATCHING PATTERN "*.hpp" PATTERN "*.h")
install(EXPORT qvntunerTargets NAMESPACE qvntuner:: DESTINATION ${QVN_INSTALL_CMAKEDIR})

configure_package_config_file(${PROJECT_SOURCE_DIR}/cmake/qvntunerConfig.cmake.in ${CMAKE_CURRENT_BINARY_DIR}/qvntunerConfig.cmake
    INSTALL_DESTINATION ${QVN_INSTALL_CMAKEDIR})
write_basic_package_version_file(${CMAKE_CURRENT_BINARY_DIR}/qvntunerConfigVersion.cmake VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/qvntunerConfig.cmake ${CMAKE_CURRENT_BINARY_DIR}/qvntunerConfigVersion.cmake
    DESTINATION ${QVN_INSTALL_CMAKEDIR})

# The file finds the prefix from its own place.
set(QVN_PKGCONFIG_DIR ${CMAKE_INSTALL_LIBDIR}/pkgconfig)
file(RELATIVE_PATH QVN_PKGCONFIG_TO_PREFIX ${CMAKE_BINARY_DIR}/${QVN_PKGCONFIG_DIR} ${CMAKE_BINARY_DIR})
configure_file(${PROJECT_SOURCE_DIR}/cmake/qvntuner.pc.in ${CMAKE_CURRENT_BINARY_DIR}/qvntuner.pc @ONLY)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/qvntuner.pc DESTINATION ${QVN_PKGCONFIG_DIR})