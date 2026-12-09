# Applies the project's warnings, as errors, to one target.
function(qvn_target_warnings target)
    # Verbose logging remains a runtime decision at every source site.
    target_compile_definitions(${target} PRIVATE SPDLOG_ACTIVE_LEVEL=SPDLOG_LEVEL_TRACE)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /WX /permissive- /utf-8)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Werror)
        # GCC 16 reports a false array-bounds warning inside libstdc++'s shared_ptr; it stays a warning.
        if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND CMAKE_CXX_COMPILER_VERSION VERSION_GREATER_EQUAL 16)
            target_compile_options(${target} PRIVATE -Wno-error=array-bounds)
        endif()
    endif()
endfunction()

include(QvnRuntime)
