# The coverage summary reports every layer under src.
# Arguments: PROJECT_ROOT.
cmake_minimum_required(VERSION 3.31)

file(STRINGS "${PROJECT_ROOT}/cmake/ci/linux-presets.sh" listed REGEX "^qvn_coverage_layers=")
string(REGEX REPLACE "^.*\\((.*)\\)$" "\\1" listed "${listed}")
separate_arguments(listed UNIX_COMMAND "${listed}")
file(GLOB folders LIST_DIRECTORIES true RELATIVE "${PROJECT_ROOT}/src" "${PROJECT_ROOT}/src/*")
set(layers)
foreach(folder IN LISTS folders)
    if(IS_DIRECTORY "${PROJECT_ROOT}/src/${folder}")
        list(APPEND layers "${folder}")
    endif()
endforeach()
list(SORT listed)
list(SORT layers)
if(NOT listed STREQUAL layers)
    message(FATAL_ERROR "qvn_coverage_layers holds '${listed}' and src holds '${layers}'.")
endif()