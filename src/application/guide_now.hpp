#pragma once

#include <chrono>
#include <optional>
#include <span>
#include <vector>

#include "application/channel_numbering.hpp"
#include "application/guide_assembler.hpp"
#include "application/guide_store.hpp"

namespace qvn::application {

/// @brief Tells what a channel shows at one instant and what follows.
struct ChannelNow {
    /// @brief The channel.
    NumberedService channel;
    /// @brief The event on the air, or none when the guide holds none for the instant.
    std::optional<GuideEvent> now;
    /// @brief The first event that starts after the instant, or none.
    std::optional<GuideEvent> next;
};

/// @brief Reads from the events of a guide what each channel of a line-up has on the air and what comes after.
class GuideNowReader final {
public:
    /// @brief Reads the guide at an instant.
    /// @param lineup The channels, in the order they are answered.
    /// @param events The events of the guide, in any order.
    /// @param at The instant, in universal time.
    /// @return One answer for each channel. An event is on the air when it started at or before the instant and ends after
    /// it; when several are, the one that started last. The next event is the one with the earliest start after the
    /// instant. Events of zero or negative length and events of services the line-up does not hold are not read.
    [[nodiscard]] std::vector<ChannelNow> read(std::span<const NumberedService> lineup, std::span<const GuideEvent> events,
        std::chrono::sys_seconds at) const;

    /// @brief Reads the guide at an instant from a source that is visited once, copying only the events the answers hold.
    /// @details The answers are those of `read`; a store of many events is not copied to find the two events
    /// of each channel.
    /// @param lineup The channels, in the order they are answered.
    /// @param source The events of the guide.
    /// @param at The instant, in universal time.
    /// @return One answer for each channel.
    [[nodiscard]] std::vector<ChannelNow> read_from(std::span<const NumberedService> lineup, const GuideEventSource& source, std::chrono::sys_seconds at) const;
};

} // namespace qvn::application
