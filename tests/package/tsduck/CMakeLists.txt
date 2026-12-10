# Finds TSDuck and prints the library of each configuration.
cmake_minimum_required(VERSION 3.31)
project(qvntuner_find_tsduck LANGUAGES NONE)
list(PREPEND CMAKE_MODULE_PATH ${MODULE_PATH})

find_package(TSDuck 3.45 REQUIRED)
# Gives a property of a target, or an empty text.
function(location_of target property result)
    get_target_property(value ${target} ${property} )
    if(NOT value)
        set(value "")
    endif()
    set(${result} "${value}" PARENT_SCOPE)
endfunction()
location_of(TSDuck::tsduck IMPORTED_LOCATION_DEBUG debug)
location_of(TSDuck::tsduck IMPORTED_LOCATION_RELEASE release)
location_of(TSDuck::tsduck IMPORTED_LOCATION single)
message(STATUS "debug=[${debug}] release=[${release}] single=[${single}]")
