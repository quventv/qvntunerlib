# A builder clears a kept suffix when none is given.
file(READ "${SCRIPT}" text)
if(text MATCHES ":\\+-DQVN_VERSION_SUFFIX")
    message(FATAL_ERROR "${SCRIPT} passes the suffix only when given, so a kept tree keeps the old one.")
endif()
if(NOT text MATCHES "qvn_version_suffix_argument|-UQVN_VERSION_SUFFIX")
    message(FATAL_ERROR "${SCRIPT} does not clear the suffix of a kept tree.")
endif()
