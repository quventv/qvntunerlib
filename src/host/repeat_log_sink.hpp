#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <tuple>
#include <vector>

#include <spdlog/details/log_msg.h>
#include <spdlog/sinks/base_sink.h>

#include "application/rate_window.hpp"

namespace qvn::host {

/// @brief Limits repeated log messages at one source site and severity with monotonic time.
class RepeatGate final {
public:
    /// @brief The monotonic clock the allowances are measured on.
    using Clock = std::chrono::steady_clock;

    /// @brief The most messages from one site in one window.
    static constexpr unsigned limit = 5;
    /// @brief The duration before a site's allowance renews.
    static constexpr auto window = std::chrono::minutes(1);
    /// @brief The most distinct sites tracked; additional sites share an overflow allowance.
    static constexpr std::size_t maximum_sites = 4096;

    /// @brief Determines whether the message fits its site's current allowance.
    /// @param message The source location, logger name and severity identify the site.
    /// @param now Monotonic time; a backward jump does not replenish the allowance.
    /// @return The prior window's suppressed count when admitted, or nothing when refused. Calls must be serialized.
    [[nodiscard]] std::optional<std::uint64_t> allow(const spdlog::details::log_msg& message, Clock::time_point now);

private:
    /// @brief A source site and a severity: the file or the logger name, the line and the level.
    using Site = std::tuple<std::string, int, spdlog::level::level_enum>;

    /// @brief The allowance of one site and the messages refused since the last admitted one.
    struct Window {
        /// @brief Counts the messages admitted.
        application::RateWindow rate{limit, window};
        /// @brief The messages refused since the window began.
        std::uint64_t suppressed = 0;
    };

    /// @brief Takes one message out of the allowance of a site.
    /// @param state The allowance.
    /// @param now The time of the message.
    /// @return The refused count of the earlier window for the first message of a window, zero for another, or nothing when refused.
    [[nodiscard]] std::optional<std::uint64_t> consume(Window& state, Clock::time_point now) const;

    /// @brief The allowance of each site seen.
    std::map<Site, Window> sites_;
    /// @brief The allowance the sites past the maximum share.
    Window overflow_;
};

/// @brief Forwards capped, single-line messages to the configured host sinks.
class RepeatLogSink final : public spdlog::sinks::base_sink<std::mutex> {
public:
    /// @brief Reads the monotonic clock used for repeat allowances.
    using Now = std::function<RepeatGate::Clock::time_point()>;
    /// @brief The most message bytes kept before formatting.
    static constexpr std::size_t maximum_payload_bytes = 8192;

    /// @brief Wraps the sinks that own the actual stdout/stderr, file or telemetry output.
    /// @param outputs The sinks to forward admitted messages to.
    /// @param now Reads monotonic time at admission.
    explicit RepeatLogSink(std::vector<spdlog::sink_ptr> outputs, Now now = RepeatGate::Clock::now);

protected:
    /// @inheritdoc
    void sink_it_(const spdlog::details::log_msg& message) override;
    /// @inheritdoc
    void flush_() override;
    /// @inheritdoc
    void set_pattern_(const std::string& pattern) override;
    /// @inheritdoc
    void set_formatter_(std::unique_ptr<spdlog::formatter> formatter) override;

private:
    /// @brief Decides which messages are admitted.
    RepeatGate gate_;
    /// @brief The sinks that take the admitted messages.
    std::vector<spdlog::sink_ptr> outputs_;
    /// @brief Reads the monotonic time.
    Now now_;
};

} // namespace qvn::host
