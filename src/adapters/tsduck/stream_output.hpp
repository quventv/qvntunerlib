#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <utility>

#include "application/guide_store.hpp"
#include "application/packet_fan_out.hpp"
#include "application/reception_sinks.hpp"
#include "application/signal_board.hpp"
#include "application/stream_diagnostic.hpp"
#include "application/time_observer.hpp"

namespace qvn::adapters {

/// @brief Consumers of one reception, called on its reading thread.
struct StreamOutput {
    /// @brief Receives whole transport packets.
    std::function<void(std::span<const std::uint8_t>)> packets;
    /// @brief Receives an announced event.
    std::function<void(application::GuideEvent)> event;
    /// @brief Receives a signal reading.
    std::function<void(const application::SignalReading&)> signal;
    /// @brief Receives notification that the stream ended.
    std::function<void()> end;
    /// @brief Takes the instants the time tables announce; it outlives the stream.
    application::TimeObserver& time;
    /// @brief Receives the stream outcome; null when no sink was supplied.
    std::shared_ptr<application::StreamDiagnostic> diagnostic{};
};

/// @brief Connects reception callbacks to the application stores.
/// @param packets The fan-out the packets are published to; it outlives the output.
/// @param sinks What the reception feeds; each member outlives the output.
/// @param tuner The index the signal board knows the tuner by.
/// @param diagnostic The optional stream outcome sink.
/// @return The callbacks.
[[nodiscard]] inline StreamOutput stream_output(application::PacketFanOut& packets, const application::ReceptionSinks& sinks, std::size_t tuner,
    std::shared_ptr<application::StreamDiagnostic> diagnostic = {})
{
    auto& events = sinks.events;
    auto& signal = sinks.signal;
    const auto& clock = sinks.clock;
    return {
        .packets = [&packets](std::span<const std::uint8_t> read) { packets.publish(read); },
        .event = [&events, &clock](application::GuideEvent event) { static_cast<void>(events.put(std::move(event), clock.now())); },
        .signal = [&signal, tuner](const application::SignalReading& reading) { signal.publish(tuner, reading); },
        .end = [&signal, tuner, &packets] { signal.clear(tuner); packets.close(); },
        .time = sinks.time,
        .diagnostic = std::move(diagnostic),
    };
}

} // namespace qvn::adapters
