qvn_add_tests(qvn_linuxdvb_tests
    SOURCES
        frontend_node_tests.cpp
        kernel_codes_tests.cpp
        linux_frontend_probe_tests.cpp
    LIBS qvn::linuxdvb)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_sources(qvn_linuxdvb_tests PRIVATE kernel_frontend_tests.cpp kernel_header_tests.cpp)
endif()
