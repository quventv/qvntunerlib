# Gives the version the product states: the project numbers and an optional pre-release suffix.
# The suffix is empty or -rcNN; the version of the package files keeps the numbers alone.
function(qvn_version_of stated numbers suffix)
    if(NOT suffix MATCHES "^(-rc[0-9][0-9])?$")
        message(FATAL_ERROR "QVN_VERSION_SUFFIX must be empty or -rcNN, not '${suffix}'.")
    endif()
    set(${stated} "${numbers}${suffix}" PARENT_SCOPE)
endfunction()