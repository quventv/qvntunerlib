#include "adapters/tsduck/tsduck_c.h"

/// @brief Reports the major version of the interface the host knows.
/// @return The version.
uint32_t QVN_TD_CALL qvn_td_version(void) { return 2; }
/// @brief Reports a minor version older than the host needs.
/// @return The version.
uint32_t QVN_TD_CALL qvn_td_minor_version(void) { return 3; }
