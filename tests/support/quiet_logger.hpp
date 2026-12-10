#pragma once

#include <memory>

#include <spdlog/logger.h>
#include <spdlog/sinks/null_sink.h>

namespace qvn::testing {

/// @brief Makes a logger that drops every line.
/// @return The logger, which is not registered with spdlog.
inline std::shared_ptr<spdlog::logger> quiet_logger()
{
    return std::make_shared<spdlog::logger>("quiet", std::make_shared<spdlog::sinks::null_sink_mt>());
}

} // namespace qvn::testing
