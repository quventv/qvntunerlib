#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>

#include "application/multiplex_decoding.hpp"
#include "application/network_time.hpp"

namespace qvn::adapters {

/// @brief Reads the events a multiplex announces into a guide store.
class TsduckEventReader final : public application::EventReading {
public:
    /// @brief Initializes a reader.
    /// @param events The store the events are kept in; it outlives this object.
    /// @param clock Answers the present instant, in universal time.
    TsduckEventReader(application::GuideStore& events, std::function<std::chrono::sys_seconds()> clock);

    /// @brief Makes a reader that hands decoded events to its consumer.
    /// @param accept Receives each event.
    /// @param time Receives the instant of each time and date table and time offset table, or null to leave them unread.
    explicit TsduckEventReader(std::function<void(application::GuideEvent)> accept, std::function<void(application::NetworkTime)> time = {});

    ~TsduckEventReader() override;

    /// @brief Reads the event information among the packets of a multiplex.
    /// @param packets Whole 188-byte packets, as the multiplex carried them. A section whose checksum is
    /// wrong is passed over, and so is an event whose start or length is not a date or a time.
    void read(std::span<const std::uint8_t> packets) override;

private:
    class Sections;
    std::unique_ptr<Sections> sections_;
};

} // namespace qvn::adapters
