#pragma once

#include <chrono>
#include <expected>
#include <memory>
#include <string>
#include <thread>

#include "adapters/tsduck/stream_output.hpp"
#include "application/reception.hpp"
#include "application/reception_parts.hpp"
#include "application/signal_board.hpp"

namespace qvn::adapters {

class TsduckPlatform;

/// @brief Reads and publishes a tuner multiplex on a dedicated thread.
/// @details The reception ends once it is silent or without its lock for longer than the lock wait.
class TsduckMultiplexStream final : public application::MultiplexStream {
public:
    /// @brief Constructs a stream without opening the device.
    /// @param device TSDuck device name, such as ":0".
    /// @param lock_wait The longest wait for a lock, and for packets or the lock to return afterwards.
    /// @param packets Packet fan-out; closed when the stream ends.
    /// @param parts What the stream feeds, the signal board updated about once a second among them; each member must outlive this object.
    /// @param tuner Signal board tuner index.
    /// @param platform The shared platform; null is refused.
    /// @param diagnostic The optional stream outcome sink.
    TsduckMultiplexStream(std::string device, std::chrono::milliseconds lock_wait, application::PacketFanOut& packets,
        const application::ReceptionParts& parts, std::size_t tuner, std::shared_ptr<const TsduckPlatform> platform,
        std::shared_ptr<application::StreamDiagnostic> diagnostic = {});

    /// @brief Makes a stream with callbacks that receive its output.
    /// @param device The tuner device name.
    /// @param lock_wait The longest wait for a lock, and for packets or the lock to return afterwards.
    /// @param output The output callbacks.
    /// @param platform The shared platform; null is refused.
    TsduckMultiplexStream(std::string device, std::chrono::milliseconds lock_wait, StreamOutput output, std::shared_ptr<const TsduckPlatform> platform);

    /// @brief Stops reading and waits for the reading thread.
    ~TsduckMultiplexStream() override;

    /// @brief Locks the tuner and starts publishing multiplex packets.
    /// @param multiplex Multiplex to read; must outlive the call.
    /// @return Success once locked, or the failure. Later lock loss ends the stream.
    /// @details Opening waits for tuning and pipe confirmation within their deadlines; subsequent packet reads are bounded to one second. Opening is not externally cancellable.
    [[nodiscard]] std::expected<void, application::TunerError> start(const domain::Multiplex& multiplex) override;

    /// @brief Stops reading and closes the source; does nothing when stopped.
    /// @details May abort a receive after start returns; it does not race the opening.
    void stop() noexcept override;

private:
    std::string device_;
    std::chrono::milliseconds lock_wait_;
    StreamOutput output_;
    std::shared_ptr<const TsduckPlatform> platform_;
    std::jthread reading_;
};

} // namespace qvn::adapters
