#include <cstdint>

/// @brief Reports a bridge version no host accepts.
/// @return The version.
extern "C" __declspec(dllexport) std::uint32_t __cdecl qvn_td_version() { return 99; }
