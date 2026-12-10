#pragma once

#include <chrono>
#include <cstddef>
#include <memory>
#include <string>
#include <string_view>
#include <utility>

#include "application/device_inventory.hpp"
#include "application/diagnostics.hpp"
#include "application/guide_store.hpp"
#include "application/multiplex_decoding.hpp"
#include "application/reception.hpp"
#include "application/signal_board.hpp"
#include "application/stream_diagnostic.hpp"
#include "application/tuner.hpp"
#include "domain/contract.hpp"

namespace qvn::application {

/// @brief Configuration for a receiving backend.
struct BackendRequest {
    /// @brief Makes a request; the port that takes the lines of the backend is the one thing it cannot go without.
    /// @param port Takes the lines the backend and its sessions write; a precondition, it is not null.
    /// @param origin Backend-specific tuner, recording or address.
    /// @param wait The longest wait for a tuner to lock.
    /// @param decoder Packet table decoder, if available.
    /// @param stream_outcomes Receives stream outcomes when the host supplies a diagnostic sink.
    explicit BackendRequest(std::shared_ptr<Diagnostics> port, std::string origin = {}, std::chrono::milliseconds wait = std::chrono::milliseconds{8000},
        std::shared_ptr<const MultiplexDecoding> decoder = {}, std::shared_ptr<StreamDiagnostic> stream_outcomes = {})
        : source(std::move(origin)), lock_wait(wait), decoding(std::move(decoder)), stream_diagnostic(std::move(stream_outcomes)),
          diagnostics(std::move(port))
    {
        QVN_EXPECTS(diagnostics != nullptr);
    }

    /// @brief Backend-specific tuner, recording or address.
    std::string source;
    /// @brief The longest wait for a tuner to lock.
    std::chrono::milliseconds lock_wait;
    /// @brief Packet table decoder, if available.
    std::shared_ptr<const MultiplexDecoding> decoding;
    /// @brief Receives stream outcomes when the host supplies a diagnostic sink.
    std::shared_ptr<StreamDiagnostic> stream_diagnostic;
    /// @brief Takes the lines the backend and its sessions write; never null.
    std::shared_ptr<Diagnostics> diagnostics;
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
