# Makes the target that writes the documentation.
option(QVN_REQUIRE_DOCS "Stop the configuration when Doxygen is missing." OFF)
find_package(Doxygen 1.9)
if(NOT DOXYGEN_FOUND)
    if(QVN_REQUIRE_DOCS)
        message(FATAL_ERROR "Doxygen 1.9 or later is required to check the documentation of the public headers.")
    endif()
    message(STATUS "Doxygen was not found: the documentation of the public headers is not checked.")
    return()
endif()
set(QVN_DOCS_DIR ${CMAKE_BINARY_DIR}/docs)
configure_file(${PROJECT_SOURCE_DIR}/docs/Doxyfile.in ${CMAKE_BINARY_DIR}/Doxyfile @ONLY)
add_custom_target(docs
    COMMAND ${CMAKE_COMMAND} -E make_directory ${QVN_DOCS_DIR}
    COMMAND ${DOXYGEN_EXECUTABLE} ${CMAKE_BINARY_DIR}/Doxyfile
    WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
    COMMENT "Writing the documentation of the public interface; a warning is an error"
    VERBATIM)