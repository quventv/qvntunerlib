#pragma once

#include <chrono>
#include <cstddef>
#include <memory>
#include <string>
#include <string_view>

#include "application/device_inventory.hpp"
#include "application/guide_store.hpp"
#include "application/multiplex_decoding.hpp"
#include "application/reception.hpp"
#include "application/signal_board.hpp"
#include "application/reception_sinks.hpp"
#include "application/stream_diagnostic.hpp"
#include "application/tuner.hpp"

namespace qvn::application {

/// @brief Configuration for a receiving backend.
struct BackendRequest {
    /// @brief Backend-specific tuner, recording or address.
    std::string source;
    /// @brief The longest wait for a tuner to lock.
    std::chrono::milliseconds lock_wait{8000};
    /// @brief Packet table decoder, if available.
    std::shared_ptr<const MultiplexDecoding> decoding{};
    /// @brief Receives stream outcomes when the host supplies a diagnostic sink.
    std::shared_ptr<StreamDiagnostic> stream_diagnostic{};
};

/// @brief Provides tuners and multiplex reception for one backend.
class TunerBackend {
public:
    virtual ~TunerBackend() = default;
    TunerBackend(const TunerBackend&) = delete;
    TunerBackend& operator=(const TunerBackend&) = delete;

    /// @brief Gets the number of tuners the backend receives with.
    /// @return The number of tuners, at least one.
    [[nodiscard]] virtual std::size_t tuners() const = 0;

    /// @brief Creates a scan tuner; close it before reception uses the same device.
    /// @param index The zero-based index of the tuner.
    /// @return The tuner.
    [[nodiscard]] virtual std::unique_ptr<Tuner> tuner(std::size_t index) const = 0;

    /// @brief Creates multiplex streaming and filtering.
    /// @param sinks What the reception feeds; each member must outlive the factory.
    /// @return The factory.
    [[nodiscard]] virtual std::unique_ptr<ReceptionFactory> reception(const ReceptionSinks& sinks) const = 0;

    /// @brief Makes what lists the tuners of the backend.
    /// @return The inventory.
    [[nodiscard]] virtual std::unique_ptr<DeviceInventory> inventory() const = 0;

protected:
    TunerBackend() = default;
};

} // namespace qvn::application
