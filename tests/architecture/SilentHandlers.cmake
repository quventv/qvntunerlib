# Counts the handlers that catch everything and do nothing, per source file.
#
# Run as a script with SOURCE_ROOT, the folder of the layers, and KNOWN, lines of "<count> <file>".
# A file with more such lines than its row fails, and so does a row above what the file holds.
cmake_minimum_required(VERSION 3.31)

set(silent "catch[ \t]*\\(\\.\\.\\.\\)[ \t]*{[ \t]*(/\\*[^*]*\\*/[ \t]*)?}")
file(GLOB_RECURSE sources RELATIVE "${SOURCE_ROOT}" "${SOURCE_ROOT}/*.cpp" "${SOURCE_ROOT}/*.hpp")
set(counted)
foreach(source IN LISTS sources)
    file(STRINGS "${SOURCE_ROOT}/${source}" lines REGEX "${silent}")
    list(LENGTH lines count)
    if(count GREATER 0)
        list(APPEND counted "${count} ${source}")
    endif()
endforeach()

file(STRINGS "${KNOWN}" known REGEX "^[0-9]")
set(failures)
foreach(row IN LISTS counted)
    if(NOT row IN_LIST known)
        list(APPEND failures "holds silent handlers its row does not state: ${row}")
    endif()
endforeach()
foreach(row IN LISTS known)
    if(NOT row IN_LIST counted)
        list(APPEND failures "row no longer true, correct or remove it: ${row}")
    endif()
endforeach()
if(failures)
    list(JOIN failures "\n  " report)
    message(FATAL_ERROR "The census of silent handlers moved:\n  ${report}")
endif()
message(STATUS "The census of silent handlers stands.")
