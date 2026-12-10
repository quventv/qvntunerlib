# Finds an installed TSDuck and defines TSDuck::tscore and TSDuck::tsduck.
# TSDuck ships no CMake package; on Windows its installer keeps one library folder per configuration.

set(_tsduck_hints "$ENV{TSDUCK}" "C:/Program Files/TSDuck")
if(WIN32)
    # The installer names a machine's folders Win64 or Arm64.
    if(CMAKE_CXX_COMPILER_ARCHITECTURE_ID MATCHES "^(ARM64|aarch64)$")
        set(_tsduck_machine "Arm64")
    else()
        set(_tsduck_machine "Win64")
    endif()
    # Several configurations: Release stands, Debug is found too.
    string(TOUPPER "${CMAKE_BUILD_TYPE}" _tsduck_build)
    if(NOT CMAKE_CONFIGURATION_TYPES AND _tsduck_build STREQUAL "DEBUG")
        set(_tsduck_lib_dir "lib/Debug-${_tsduck_machine}")
    else()
        set(_tsduck_lib_dir "lib/Release-${_tsduck_machine}")
    endif()
    set(_tsduck_debug_dir "lib/Debug-${_tsduck_machine}")
else()
    set(_tsduck_lib_dir "lib")
endif()

find_path(TSDuck_CORE_INCLUDE_DIR NAMES tsVersion.h HINTS ${_tsduck_hints} PATH_SUFFIXES tscore include/tscore)
find_path(TSDuck_INCLUDE_DIR NAMES tsTuner.h HINTS ${_tsduck_hints} PATH_SUFFIXES tsduck include/tsduck)
find_library(TSDuck_CORE_LIBRARY NAMES tscore HINTS ${_tsduck_hints} PATH_SUFFIXES ${_tsduck_lib_dir})
find_library(TSDuck_LIBRARY NAMES tsduck HINTS ${_tsduck_hints} PATH_SUFFIXES ${_tsduck_lib_dir})
if(WIN32 AND CMAKE_CONFIGURATION_TYPES)
    find_library(TSDuck_CORE_LIBRARY_DEBUG NAMES tscore HINTS ${_tsduck_hints} PATH_SUFFIXES ${_tsduck_debug_dir})
    find_library(TSDuck_LIBRARY_DEBUG NAMES tsduck HINTS ${_tsduck_hints} PATH_SUFFIXES ${_tsduck_debug_dir})
endif()

# Names the library of each configuration the search found.
function(qvn_tsduck_locate target release debug)
    if(debug)
        set_target_properties(${target} PROPERTIES IMPORTED_CONFIGURATIONS "RELEASE;DEBUG"
            IMPORTED_LOCATION_RELEASE "${release}" IMPORTED_LOCATION_DEBUG "${debug}"
            MAP_IMPORTED_CONFIG_RELWITHDEBINFO RELEASE MAP_IMPORTED_CONFIG_MINSIZEREL RELEASE)
    else()
        set_target_properties(${target} PROPERTIES IMPORTED_LOCATION "${release}")
    endif()
endfunction()

if(TSDuck_CORE_INCLUDE_DIR)
    set(_tsduck_parts)
    foreach(_part TS_VERSION_MAJOR TS_VERSION_MINOR TS_COMMIT)
        file(STRINGS "${TSDuck_CORE_INCLUDE_DIR}/tsVersion.h" _line REGEX "^#define ${_part} +[0-9]+")
        string(REGEX REPLACE "^#define ${_part} +([0-9]+).*" "\\1" _value "${_line}")
        list(APPEND _tsduck_parts "${_value}")
    endforeach()
    list(JOIN _tsduck_parts "." TSDuck_VERSION)
endif()

include(FindPackageHandleStandardArgs)
find_package_handle_standard_args(TSDuck
    REQUIRED_VARS TSDuck_LIBRARY TSDuck_CORE_LIBRARY TSDuck_INCLUDE_DIR TSDuck_CORE_INCLUDE_DIR
    VERSION_VAR TSDuck_VERSION)

if(TSDuck_FOUND AND NOT TARGET TSDuck::tsduck)
    get_filename_component(TSDuck_RUNTIME_DIR "${TSDuck_LIBRARY}" DIRECTORY)
    add_library(TSDuck::tscore UNKNOWN IMPORTED)
    qvn_tsduck_locate(TSDuck::tscore "${TSDuck_CORE_LIBRARY}" "${TSDuck_CORE_LIBRARY_DEBUG}")
    set_target_properties(TSDuck::tscore PROPERTIES INTERFACE_INCLUDE_DIRECTORIES "${TSDuck_CORE_INCLUDE_DIR}")
    if(WIN32)
        set_target_properties(TSDuck::tscore PROPERTIES INTERFACE_COMPILE_DEFINITIONS "_TSCOREDLL_USE;_TSDUCKDLL_USE")
    endif()
    if(NOT MSVC)
        # The TSDuck headers load packet words unaligned; the alignment sanitizer would stop every case there.
        set_target_properties(TSDuck::tscore PROPERTIES INTERFACE_COMPILE_OPTIONS "-fno-sanitize=alignment")
    endif()
    add_library(TSDuck::tsduck UNKNOWN IMPORTED)
    qvn_tsduck_locate(TSDuck::tsduck "${TSDuck_LIBRARY}" "${TSDuck_LIBRARY_DEBUG}")
    set_target_properties(TSDuck::tsduck PROPERTIES INTERFACE_INCLUDE_DIRECTORIES "${TSDuck_INCLUDE_DIR}"
        INTERFACE_LINK_LIBRARIES TSDuck::tscore)
endif()