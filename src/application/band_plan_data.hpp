#pragma once

#include <string_view>

namespace qvn::application {

/// @brief Gets the plan table compiled into the library.
/// @return The table text, with static storage.
[[nodiscard]] std::string_view embedded_band_plan_text() noexcept;

} // namespace qvn::application
