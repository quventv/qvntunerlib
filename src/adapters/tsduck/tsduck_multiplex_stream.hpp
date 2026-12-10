#pragma once

#include <chrono>
#include <expected>
#include <future>
#include <memory>
#include <stop_token>
#include <string>
#include <thread>

#include "adapters/tsduck/stream_output.hpp"
#include "application/reception.hpp"
#include "application/reception_parts.hpp"
#include "application/signal_board.hpp"

namespace qvn::adapters {

class TsduckPlatform;
class TsduckSession;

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
    /// @brief Says how the reading ended.
    struct Ending;

    /// @brief Runs on the reading thread from the opening to the end.
    /// @param stop The request to stop.
    /// @param multiplex The multiplex to read.
    /// @param tuned Receives whether the tuner locked.
    void run(std::stop_token stop, const domain::Multiplex& multiplex, std::promise<std::expected<void, application::TunerError>>& tuned);

    /// @brief Tunes, confirms the reception and sets the read timeout.
    /// @param session The open session.
    /// @param multiplex The multiplex.
    /// @return Nothing once the multiplex is locked, or why not.
    [[nodiscard]] std::expected<void, application::TunerError> lock(TsduckSession& session, const domain::Multiplex& multiplex) const;

    /// @brief Reads and publishes packets until a stop, a loss of the signal or a fault.
    /// @param stop The request to stop.
    /// @param session The locked session.
    /// @return How the reading ended; a fault is a failed ending, not an exception.
    [[nodiscard]] Ending read(const std::stop_token& stop, TsduckSession& session);

    /// @brief Tells the consumers that the stream ended and says how.
    /// @param stop The request to stop.
    /// @param ending How the reading ended.
    void finish(const std::stop_token& stop, Ending ending);

    std::string device_;
    std::chrono::milliseconds lock_wait_;
    StreamOutput output_;
    std::shared_ptr<const TsduckPlatform> platform_;
    std::jthread reading_;
};

} // namespace qvn::adapters
