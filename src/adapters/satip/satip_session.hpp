#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <span>
#include <string>

#include "application/diagnostics.hpp"
#include "application/signal_board.hpp"
#include "application/tuner.hpp"

namespace qvn::adapters {

/// @brief Owns one unicast SAT>IP RTSP session and its RTP/RTCP reception.
class SatIpSession final {
public:
    /// @brief The number of tuner indices represented by one configured server.
    static constexpr std::size_t tuner_count = 1;
    /// @brief Initializes an unopened session.
    /// @param source The configured RTSP server address.
    /// @param index The local tuner index; one configured session uses index zero.
    /// @param wait The longest wait for setup, play and lock.
    /// @param diagnostics Takes the lines the session writes; it must outlive the session.
    SatIpSession(std::string source, std::size_t index, std::chrono::milliseconds wait, application::Diagnostics& diagnostics);
    ~SatIpSession();

    SatIpSession(const SatIpSession&) = delete;
    SatIpSession& operator=(const SatIpSession&) = delete;

    /// @brief Tunes and starts playing a multiplex, waiting for an announced lock.
    /// @param multiplex The carrier.
    /// @return The named refusal, or success.
    [[nodiscard]] std::expected<void, application::TunerError> start(const domain::Multiplex& multiplex);
    /// @brief Tears down the session and releases its sockets.
    void stop() noexcept;
    /// @brief Takes the packets of the frames that have arrived.
    /// @details Invalid frames are dropped and counted; the loss is warned at most every twelve seconds.
    /// @return Whole packets, valid until the next call.
    [[nodiscard]] std::span<const std::uint8_t> packets();
    /// @brief Reads the most recent real-time reception announcement.
    /// @return Its reading or the refusal when the session or announcement is lost.
    [[nodiscard]] std::expected<application::SignalReading, application::TunerError> signal();
    /// @brief Gets the pace of the OPTIONS requests that keep the session alive.
    /// @return Half the timeout the server stated, or half of sixty seconds when it stated none, and at least one second; zero when no session plays.
    [[nodiscard]] std::chrono::seconds keepalive() const noexcept;
    /// @brief Probes the configured server without creating a tuner session.
    /// @return Success when the server answers RTSP, or the named refusal.
    [[nodiscard]] std::expected<void, application::TunerError> present() const;

private:
    class Connection;
    void report_dropped_frames();

    std::unique_ptr<Connection> connection_;
    std::string source_;
    std::size_t index_;
    std::chrono::milliseconds wait_;
    application::Diagnostics& diagnostics_;
};

} // namespace qvn::adapters
