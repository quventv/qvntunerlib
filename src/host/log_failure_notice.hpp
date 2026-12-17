#pragma once

#include <atomic>
#include <memory>
#include <ostream>
#include <string>
#include <utility>

#include "application/log_failure_counter.hpp"

namespace qvn::host {

/// @brief Takes the failures of the logger of the host: counts each, and tells of the first once on a stream the logger does not use.
class LogFailureNotice final {
public:
    /// @brief Makes the notice.
    /// @param failures Counts the failures; `/health` reports the count.
    /// @param warning Takes the one line that tells of the first failure; it outlives the notice and is not written through the logger.
    LogFailureNotice(std::shared_ptr<application::LogFailureCounter<>> failures, std::ostream& warning) noexcept
        : failures_(std::move(failures)), warning_(warning)
    {
    }

    /// @brief Takes one failure.
    /// @param message What the logger said; it is kept to `LoggableMessage::longest` characters and withheld when it may name a folder.
    void operator()(const std::string& message) noexcept;

private:
    /// @brief Counts the failures.
    std::shared_ptr<application::LogFailureCounter<>> failures_;
    /// @brief Takes the line that tells of the first failure.
    std::ostream& warning_;
    /// @brief Set once the first failure was told.
    std::atomic_flag told_{};
};

} // namespace qvn::host
