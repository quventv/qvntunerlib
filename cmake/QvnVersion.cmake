# Joins the project numbers and an optional -rcNN suffix.
function(qvn_version_of stated numbers suffix)
    if(NOT suffix MATCHES "^(-rc[0-9][0-9])?$")
        message(FATAL_ERROR "QVN_VERSION_SUFFIX must be empty or -rcNN, not '${suffix}'.")
    endif()
    set(${stated} "${numbers}${suffix}" PARENT_SCOPE)
endfunction()