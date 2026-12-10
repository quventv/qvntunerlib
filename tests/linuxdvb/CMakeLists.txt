qvn_add_tests(qvn_linuxdvb_tests
    SOURCES
        frontend_node_tests.cpp
        kernel_codes_tests.cpp
        linux_frontend_probe_tests.cpp
    LIBS qvn::linuxdvb)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_sources(qvn_linuxdvb_tests PRIVATE kernel_frontend_tests.cpp kernel_header_tests.cpp)
    # SYS_DVBC2 is an enumerator, so only the compiler can tell whether the header of the build has it.
    include(CheckCXXSourceCompiles)
    check_cxx_source_compiles("#include <sys/ioctl.h>\n#include <linux/dvb/frontend.h>\nint main() { return SYS_DVBC2; }" QVN_KERNEL_HEADER_HAS_SYS_DVBC2)
    if(QVN_KERNEL_HEADER_HAS_SYS_DVBC2)
        target_compile_definitions(qvn_linuxdvb_tests PRIVATE QVN_KERNEL_HEADER_HAS_SYS_DVBC2)
    endif()
endif()
