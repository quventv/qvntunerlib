#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <span>
#include <string>

#include "application/device_inventory.hpp"
#include "application/diagnostics.hpp"
#include "application/signal_board.hpp"
#include "application/tuner.hpp"

namespace qvn::adapters {

/// @brief Owns the two connections of the qvnusbdvb version-two bridge.
class UsbHostSession final {
public:
    /// @brief Initializes an unopened bridge session.
    /// @param source The local socket path.
    /// @param index The tuner index; the bridge serves only index zero.
    /// @param wait The longest wait for lock.
    /// @brief Makes a session on a bridge socket.
    /// @param source The path of the socket.
    /// @param index The tuner index.
    /// @param wait The longest wait for a lock.
    /// @param diagnostics Takes the lines the session writes; it must outlive the session.
    UsbHostSession(std::string source, std::size_t index, std::chrono::milliseconds wait, application::Diagnostics& diagnostics);
    ~UsbHostSession();

    /// @brief Opens control, tunes the bridge and opens the stream.
    /// @param multiplex The carrier.
    /// @return The refusal, or success.
    [[nodiscard]] std::expected<void, application::TunerError> start(const domain::Multiplex& multiplex);
    /// @brief Closes both connections, releasing the tuner.
    void stop() noexcept;
    /// @brief Reads aligned transport packets without waiting.
    /// @return The bytes, valid until the next call to packets.
    [[nodiscard]] std::span<const std::uint8_t> packets();
    /// @brief Reads tuner status from the bridge.
    /// @return Lock state or device failure; no invented measures.
    [[nodiscard]] std::expected<application::SignalReading, application::TunerError> signal();

    /// @brief Lists the device when the bridge is present.
    /// @return A device, no device when absent, or a protocol or communication refusal.
    [[nodiscard]] std::expected<std::optional<application::TunerDevice>, application::TunerError> device();

private:
    struct Connection;
    std::unique_ptr<Connection> connection_;
    std::string source_;
    std::size_t index_;
    std::chrono::milliseconds wait_;
    application::Diagnostics& diagnostics_;
};

} // namespace qvn::adapters
