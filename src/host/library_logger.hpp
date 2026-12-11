#pragma once

#include <memory>
#include <vector>

#include <spdlog/logger.h>
#include <spdlog/sinks/sink.h>

namespace qvn::host {

/// @brief Makes the logger the library writes to when the program supplies none.
class LibraryLogger final {
public:
    /// @brief Makes a logger named `qvntuner` that writes to the standard error.
    /// @return The logger; it is not registered with spdlog, so the default logger of the program is untouched.
    [[nodiscard]] std::shared_ptr<spdlog::logger> make() const;

    /// @brief Makes a logger named `qvntuner` whose lines pass the cap of repeated lines before they reach the outputs.
    /// @param outputs The sinks that take the admitted lines.
    /// @return The logger; a source site and severity admit five lines a minute, as `RepeatLogSink` counts them. It is not registered with spdlog.
    [[nodiscard]] std::shared_ptr<spdlog::logger> make(std::vector<spdlog::sink_ptr> outputs) const;

    /// @brief Makes the logger a catalog writes to: `make` with the cap of repeated lines over the standard error.
    /// @return The logger; it is not registered with spdlog.
    [[nodiscard]] std::shared_ptr<spdlog::logger> capped() const;
};

} // namespace qvn::host
