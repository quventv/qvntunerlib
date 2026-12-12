#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <span>
#include <string>

#include "application/diagnostics.hpp"
#include "application/drop_report.hpp"
#include "application/signal_board.hpp"
#include "application/tuner.hpp"

namespace qvn::adapters {

/// @brief Asks the network for a configured HDHomeRun device.
class HdHomeRunDiscovery final {
public:
    /// @brief Counts tuners of the configured device presently found.
    /// @param source The address or identifier.
    /// @return Zero when not found, or a named discovery failure.
    [[nodiscard]] std::expected<std::size_t, application::TunerError> tuners(const std::string& source) const;
};

/// @brief Owns a libhdhomerun device, its lock and its streaming target.
class HdHomeRunSession final {
public:
    /// @brief Opens no network connection until tuned.
    /// @param source The device address or device identifier.
    /// @param index The tuner index.
    /// @param wait The longest time to poll for lock.
    /// @param diagnostics Takes the lines the session writes; it must outlive the session.
    HdHomeRunSession(std::string source, std::size_t index, std::chrono::milliseconds wait, application::Diagnostics& diagnostics);
    ~HdHomeRunSession();
    HdHomeRunSession(const HdHomeRunSession&) = delete;
    HdHomeRunSession& operator=(const HdHomeRunSession&) = delete;

    /// @brief Acquires the tuner, tunes it and starts receiving packets.
    /// @param multiplex The carrier.
    /// @return The refusal, or success.
    [[nodiscard]] std::expected<void, application::TunerError> start(const domain::Multiplex& multiplex);
    /// @brief Stops the target and releases only this session's lock.
    void stop() noexcept;
    /// @brief Reads whole packets currently available.
    /// @return Bytes valid until the next call to this session.
    [[nodiscard]] std::span<const std::uint8_t> packets();
    /// @brief Reads the device's lock and percentage measures.
    /// @return The reading, or the communication failure.
    [[nodiscard]] std::expected<application::SignalReading, application::TunerError> signal();
private:
    struct Device;

    [[nodiscard]] std::expected<void, application::TunerError> open_device();
    [[nodiscard]] std::expected<void, application::TunerError> lock_tuner();
    [[nodiscard]] std::expected<void, application::TunerError> tune_channel(const std::string& channel);
    [[nodiscard]] std::expected<void, application::TunerError> await_lock();
    [[nodiscard]] std::expected<void, application::TunerError> start_stream();

    std::unique_ptr<Device> device_;
    std::uint64_t dropped_batches_ = 0;
    application::DropReport drops_;
    std::string source_;
    std::size_t index_;
    std::chrono::milliseconds wait_;
    application::Diagnostics& diagnostics_;
};

} // namespace qvn::adapters
