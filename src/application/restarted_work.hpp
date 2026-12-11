#pragma once

#include <concepts>
#include <stop_token>
#include <string_view>

#include "application/diagnostics.hpp"
#include "application/handled_exception.hpp"
#include "domain/contract.hpp"

namespace qvn::application {

/// @brief Runs a worker body again after it throws.
/// @details Gives up after `most_failures` throws with no `worked` between.
class RestartedWork final {
public:
    /// @brief Initializes the runner.
    /// @param diagnostics The sink of the failure lines; it outlives this object.
    /// @param site The site named in the lines; the text it views must outlive this object.
    /// @param most_failures The failures in a row that end the work.
    /// @pre `most_failures` is more than zero.
    RestartedWork(Diagnostics& diagnostics, std::string_view site, unsigned most_failures) : diagnostics_(diagnostics), site_(site), most_failures_(most_failures)
    {
        QVN_EXPECTS(most_failures_ > 0);
    }

    /// @brief Runs the body until it returns, a stop is requested or it fails too often.
    /// @tparam Body A callable with no arguments.
    /// @param stop The stop token of the thread.
    /// @param body The work.
    template <std::invocable<> Body>
    void run(const std::stop_token& stop, const Body& body)
    {
        while (!stop.stop_requested()) {
            try {
                body();
                return;
            } catch (...) {
                ++failures_;
                diagnostics_.error(site_, "The work failed ({} in a row) and starts again: {}.", failures_, HandledException().text());
                if (failures_ >= most_failures_) {
                    diagnostics_.error(site_, "The work was given up after {} failures in a row.", failures_);
                    return;
                }
            }
        }
    }

    /// @brief Resets the failures in a row.
    void worked() noexcept { failures_ = 0; }

    /// @brief Gets the failures in a row.
    /// @return The count.
    [[nodiscard]] unsigned failures() const noexcept { return failures_; }

private:
    /// @brief Takes the lines of the failures.
    Diagnostics& diagnostics_;
    /// @brief The site the lines name; viewed, not copied.
    std::string_view site_;
    /// @brief The failures in a row that end the work.
    unsigned most_failures_;
    /// @brief The failures since the work last worked.
    unsigned failures_ = 0;
};

} // namespace qvn::application