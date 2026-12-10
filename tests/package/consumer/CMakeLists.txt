cmake_minimum_required(VERSION 3.31)
project(qvntuner_consumer LANGUAGES C CXX)
enable_testing()

find_package(qvntuner ${QVN_REQUIRED_VERSION} CONFIG REQUIRED COMPONENTS server)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_C_STANDARD 11)
add_executable(consumer_cxx main.cpp)
target_link_libraries(consumer_cxx PRIVATE qvntuner::qvntuner qvntuner::server)
add_executable(consumer_c main.c)
target_link_libraries(consumer_c PRIVATE qvntuner::c_api)

foreach(program IN ITEMS consumer_cxx consumer_c)
    # Windows finds a library beside the program.
    if(WIN32)
        add_custom_command(TARGET ${program} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_RUNTIME_DLLS:${program}> $<TARGET_FILE_DIR:${program}>
            COMMAND_EXPAND_LISTS)
    endif()
    add_test(NAME ${program} COMMAND ${program} ${CMAKE_CURRENT_BINARY_DIR})
endforeach()
# The server runs where a recording is read.
set_tests_properties(consumer_cxx PROPERTIES SKIP_RETURN_CODE 77)