#pragma once

#include <memory>

#include <spdlog/logger.h>

namespace qvn::host {

/// @brief Makes the logger the library writes to when the program supplies none.
class LibraryLogger final {
public:
    /// @brief Makes a logger named `qvntuner` that writes to the standard error.
    /// @return The logger; it is not registered with spdlog, so the default logger of the program is untouched.
    [[nodiscard]] std::shared_ptr<spdlog::logger> make() const;
};

} // namespace qvn::host
