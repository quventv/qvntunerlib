add_library(qvn_domain INTERFACE)
add_library(qvn::domain ALIAS qvn_domain)
target_include_directories(qvn_domain INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/..)
