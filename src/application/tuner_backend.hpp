#pragma once

#include <chrono>
#include <cstddef>
#include <memory>
#include <string>
#include <string_view>

#include "application/device_inventory.hpp"
#include "application/diagnostics.hpp"
#include "application/guide_store.hpp"
#include "application/multiplex_decoding.hpp"
#include "application/reception.hpp"
#include "application/signal_board.hpp"
#include "application/silent_diagnostics.hpp"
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
    /// @brief Takes the lines the backend and its sessions write; never null, silent until the host supplies its own.
    std::shared_ptr<Diagnostics> diagnostics = std::make_shared<SilentDiagnostics>();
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
    /// @param events Event store; must outlive the factory.
    /// @param signal Signal board; must outlive the factory.
    /// @return The factory.
    [[nodiscard]] virtual std::unique_ptr<ReceptionFactory> reception(GuideStore& events, SignalBoard& signal) const = 0;

    /// @brief Makes what lists the tuners of the backend.
    /// @return The inventory.
    [[nodiscard]] virtual std::unique_ptr<DeviceInventory> inventory() const = 0;

protected:
    TunerBackend() = default;
};

} // namespace qvn::application
