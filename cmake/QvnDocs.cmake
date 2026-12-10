# Makes the target that writes the documentation.
find_package(Doxygen 1.9)
if(NOT DOXYGEN_FOUND)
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