#include "host/library_logger.hpp"

#include <utility>

#include <spdlog/sinks/stdout_color_sinks.h>

#include "host/repeat_log_sink.hpp"

namespace qvn::host {

std::shared_ptr<spdlog::logger> LibraryLogger::make() const
{
    return std::make_shared<spdlog::logger>("qvntuner", std::make_shared<spdlog::sinks::stderr_color_sink_mt>());
}

std::shared_ptr<spdlog::logger> LibraryLogger::make(std::vector<spdlog::sink_ptr> outputs) const
{
    return std::make_shared<spdlog::logger>("qvntuner", std::make_shared<RepeatLogSink>(std::move(outputs)));
}

std::shared_ptr<spdlog::logger> LibraryLogger::capped() const
{
    return make(std::vector<spdlog::sink_ptr>{std::make_shared<spdlog::sinks::stderr_color_sink_mt>()});
}

} // namespace qvn::host
