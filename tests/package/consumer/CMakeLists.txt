cmake_minimum_required(VERSION 3.31)
project(qvntuner_consumer LANGUAGES C CXX)
enable_testing()

find_package(qvntuner ${QVN_REQUIRED_VERSION} CONFIG REQUIRED COMPONENTS server)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_C_STANDARD 23)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
add_executable(consumer_cxx main.cpp)
target_link_libraries(consumer_cxx PRIVATE qvntuner::qvntuner qvntuner::server)
add_executable(consumer_c main.c)
target_link_libraries(consumer_c PRIVATE qvntuner::c_api)

# A program that links the archives needs the bridges.
set(bridges)
if(WIN32)
    file(GLOB bridges ${qvntuner_BRIDGE_DIR}/*.dll ${qvntuner_BRIDGE_DIR}/ts*.names ${qvntuner_BRIDGE_DIR}/ts*.xml)
elseif(APPLE)
    file(GLOB bridges ${qvntuner_BRIDGE_DIR}/libqvn_*_bridge.dylib)
endif()
if(WIN32 OR APPLE)
    if(NOT bridges)
        message(FATAL_ERROR "The package holds no bridge in ${qvntuner_BRIDGE_DIR}.")
    endif()
endif()
foreach(program IN ITEMS consumer_cxx consumer_c)
    if(bridges)
        add_custom_command(TARGET ${program} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different ${bridges} $<TARGET_FILE_DIR:${program}>)
    endif()
    # Windows finds a library beside the program.
    if(WIN32)
        add_custom_command(TARGET ${program} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_RUNTIME_DLLS:${program}> $<TARGET_FILE_DIR:${program}>
            COMMAND_EXPAND_LISTS)
    endif()
    add_test(NAME ${program} COMMAND ${program} ${CMAKE_CURRENT_BINARY_DIR})
endforeach()
