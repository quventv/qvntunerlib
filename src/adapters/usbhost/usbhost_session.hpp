#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include <nlohmann/json_fwd.hpp>

#include "application/device_inventory.hpp"
#include "application/device_passport.hpp"
#include "application/diagnostics.hpp"
#include "application/signal_board.hpp"
#include "application/tuner.hpp"

namespace qvn::adapters {

/// @brief What the frontend behind the bridge says of itself, as the bridge of protocol 3 reports it.
/// @details Each field is nothing when the bridge did not state it; a limit is a range only when the bridge gave both ends.
struct BridgeCapabilities {
    /// @brief The USB vendor of the device.
    std::optional<std::uint16_t> vendor_id;
    /// @brief The USB product of the device.
    std::optional<std::uint16_t> product_id;
    /// @brief The number of the USB bus the device is on.
    std::optional<std::uint8_t> bus;
    /// @brief The ports from the root hub to the device; empty when the bridge did not state them.
    std::vector<std::uint8_t> port_path;
    /// @brief The serial number of the device. It identifies hardware and is written in no log and no document.
    std::optional<std::string> serial;
    /// @brief Whether the bridge stated a bus, ports or a serial number that is not well formed, and so left out of this record.
    bool placement_refused = false;
    /// @brief The name of the driver that serves the device.
    std::optional<std::string> driver;
    /// @brief The carrier frequencies the frontend covers, in hertz.
    std::optional<application::ValueRange> frequency_hertz;
    /// @brief The symbol rates the frontend covers, in bauds.
    std::optional<application::ValueRange> symbol_rate;
    /// @brief Whether the frontend selects among the pipes of a multiple-stream carrier.
    std::optional<bool> multiple_plp;
    /// @brief Whether the frontend detects the error correction itself.
    std::optional<bool> fec_auto;
};

/// @brief Makes the text that tells one USB device from another of its model.
/// @param capabilities What the bridge said of the device.
/// @return `usb:<vendor>:<product>:<serial>` when the device has a serial number, the model left out where the bridge did not state it,
/// otherwise `usb:<bus>-<ports>` with the ports joined by dots, and nothing when the bridge stated neither.
[[nodiscard]] std::string usb_identity_of(const BridgeCapabilities& capabilities);

/// @brief What the bridge says of the tuner it serves before any tuning.
struct BridgeDescription {
    /// @brief The name the demodulator driver gives its frontend.
    std::string name;
    /// @brief The systems the tuner receives and this client knows, in the order the bridge lists them.
    std::vector<application::DeliverySystem> systems;
    /// @brief The capabilities, when the bridge speaks protocol 3 and the tuner is not in use by another client.
    std::optional<BridgeCapabilities> capabilities;
};

/// @brief Owns the two connections of the qvnusbdvb bridge.
class UsbHostSession final {
public:
    /// @brief Makes a session on a bridge socket, opened by `start`.
    /// @param source The path of the socket.
    /// @param index The tuner index; the bridge serves only index zero.
    /// @param wait The longest wait for a lock.
    /// @param diagnostics Takes the lines the session writes; it must outlive the session.
    UsbHostSession(std::string source, std::size_t index, std::chrono::milliseconds wait, application::Diagnostics& diagnostics);
    /// @brief Closes both connections.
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
    /// @return The lock and the measures the bridge states, with or without a lock, or the failure of the device; a measure the bridge does not state is left out.
    [[nodiscard]] std::expected<application::SignalReading, application::TunerError> signal();

    /// @brief Lists the device when the bridge is present.
    /// @return A device, no device when absent, or a protocol or communication refusal.
    [[nodiscard]] std::expected<std::optional<application::TunerDevice>, application::TunerError> device();

    /// @brief Reads what the bridge says of its tuner, without tuning it; a tuner another client uses is described by the refusal.
    /// @return The description, nothing when the bridge is absent or its device is gone, or a protocol or communication refusal.
    [[nodiscard]] std::expected<std::optional<BridgeDescription>, application::TunerError> describe();

    /// @brief Tells whether the bridge, when `device` last asked it, stated a place or a serial number that is not well formed.
    /// @return Whether it did; the device was then named without that part.
    [[nodiscard]] bool placement_refused() const noexcept { return placement_refused_; }

private:
    struct Connection;
    /// @brief Names how far the stream connection of a tune has come.
    enum class StreamPhase {
        /// @brief No stream connection is open yet.
        waiting,
        /// @brief The stream connection is open and no status was read since.
        opened,
        /// @brief A status was read with the stream connection open.
        settled,
    };
    /// @brief Writes a warning when the bridge reports data lost since the last status it gave.
    /// @details Bytes discarded up to the first status after the stream connection opens had no reader by design, and are written at Debug.
    /// @param status The status answer of the bridge.
    void report_losses(const nlohmann::json& status);

    std::unique_ptr<Connection> connection_;
    // The counts of the last status the bridge gave.
    std::uint64_t overflows_seen_ = 0;
    std::uint64_t discarded_seen_ = 0;
    StreamPhase stream_phase_ = StreamPhase::waiting;
    std::string source_;
    std::size_t index_;
    std::chrono::milliseconds wait_;
    application::Diagnostics& diagnostics_;
    bool placement_refused_ = false;
};

} // namespace qvn::adapters
