#include "adapters/tsduck/tsduck_c.h"

/// @brief Reports a bridge version no host accepts.
/// @return The version.
uint32_t QVN_TD_CALL qvn_td_version(void) { return 1; }
