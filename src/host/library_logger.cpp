#include "host/library_logger.hpp"

#include <spdlog/sinks/stdout_color_sinks.h>

namespace qvn::host {

std::shared_ptr<spdlog::logger> LibraryLogger::make() const
{
    return std::make_shared<spdlog::logger>("qvntuner", std::make_shared<spdlog::sinks::stderr_color_sink_mt>());
}

} // namespace qvn::host
