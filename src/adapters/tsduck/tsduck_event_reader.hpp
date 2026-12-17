#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>

#include "application/multiplex_decoding.hpp"
#include "application/reception_parts.hpp"
#include "application/time_observer.hpp"

namespace qvn::adapters {

/// @brief Reads the events a multiplex announces into a guide store.
class TsduckEventReader final : public application::EventReading {
public:
    /// @brief Initializes a reader that keeps the events in the store of the parts and hands them the instants of the time tables.
    /// @param parts The store, the time observer and the clock; each outlives this object.
    explicit TsduckEventReader(const application::ReceptionParts& parts);

    /// @brief Makes a reader that hands decoded events to its consumer and leaves the time tables unread.
    /// @param accept Receives each event.
    explicit TsduckEventReader(std::function<void(application::GuideEvent)> accept);

    /// @brief Makes a reader that hands decoded events and the instants of the time tables to their consumers.
    /// @param accept Receives each event.
    /// @param time Takes the instant of each time and date table and time offset table; it outlives this object.
    TsduckEventReader(std::function<void(application::GuideEvent)> accept, application::TimeObserver& time);

    ~TsduckEventReader() override;

    /// @brief Reads the event information among the packets of a multiplex.
    /// @param packets Whole 188-byte packets, as the multiplex carried them. A packet flagged as an error is
    /// passed over, and so are a section whose checksum is wrong and an event whose start or length is not a date or a time.
    void read(std::span<const std::uint8_t> packets) override;

private:
    class Sections;
    std::unique_ptr<Sections> sections_;
};

} // namespace qvn::adapters
