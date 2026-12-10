#pragma once

#include <chrono>
#include <cstddef>
#include <expected>
#include <string>
#include <utility>

#include "application/device_capability_probe.hpp"
#include "application/diagnostics.hpp"

namespace qvn::adapters {

/// @brief Reads the passport of the tuner behind a qvnusbdvb bridge from what the bridge says of it, without tuning.
class UsbHostProbe final : public application::DeviceCapabilityProbe {
public:
    /// @brief Makes a probe of the bridge on a socket.
    /// @param source The path of the socket.
    /// @param wait The longest wait the bridge session makes.
    /// @param diagnostics Takes the lines the probe and its session write; it must outlive the probe.
    UsbHostProbe(std::string source, std::chrono::milliseconds wait, application::Diagnostics& diagnostics) noexcept
        : source_(std::move(source)), wait_(wait), diagnostics_(diagnostics) {}

    /// @inheritdoc
    /// @details The passport of a tuner another client uses holds the identity and the systems the bridge tells a refused
    /// client, and no capabilities; a bridge older than protocol 3 is refused, and so is not probed.
    [[nodiscard]] std::expected<application::DevicePassport, application::TunerError> probe(
        const application::TunerDevice& device, std::size_t ordinal) const override;

private:
    std::string source_;
    std::chrono::milliseconds wait_;
    application::Diagnostics& diagnostics_;
};

} // namespace qvn::adapters