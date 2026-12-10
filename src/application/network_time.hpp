#pragma once

#include <chrono>

namespace qvn::application {

/// @brief Carries the instant a multiplex announces in its time tables.
struct NetworkTime {
    /// @brief The instant, in universal time, as the time and date table or the time offset table gave it.
    std::chrono::sys_seconds utc;
};

} // namespace qvn::application
