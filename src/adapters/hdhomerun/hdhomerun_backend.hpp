#pragma once

#include <chrono>

#include "adapters/hdhomerun/hdhomerun_session.hpp"
#include "adapters/packetinput/packet_input.hpp"

namespace qvn::adapters {

/// @brief Scans a network HDHomeRun through its libhdhomerun session.
using HdHomeRunNetworkTuner = PacketInputTuner<HdHomeRunSession>;

/// @brief Receives multiplexes from one configured HDHomeRun device.
class HdHomeRunBackend final : public application::TunerBackend {
public:
    /// @brief The times the device is asked how many tuners it has before one is assumed.
    static constexpr unsigned count_attempts = 3;

    /// @brief Makes a backend for the configured network device.
    /// @param request The device source, lock wait and decoder.
    /// @param retry_pause The wait between two asks of the tuner count. A device that is slow to answer, as one that has
    /// just been plugged in or woken is, would otherwise count as one tuner for as long as the process lives.
    explicit HdHomeRunBackend(application::BackendRequest request, std::chrono::milliseconds retry_pause = std::chrono::milliseconds(500));

    /// @inheritdoc
    [[nodiscard]] std::size_t tuners() const override;
    /// @inheritdoc
    [[nodiscard]] std::unique_ptr<application::Tuner> tuner(std::size_t index) const override;
    /// @inheritdoc
    [[nodiscard]] std::unique_ptr<application::ReceptionFactory> reception(application::GuideStore& events, application::SignalBoard& signal) const override;
    /// @inheritdoc
    [[nodiscard]] std::unique_ptr<application::DeviceInventory> inventory() const override;

private:
    application::BackendRequest request_;
    std::size_t count_;
};

} // namespace qvn::adapters
