#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <expected>
#include <string>
#include <string_view>
#include <utility>

#include "adapters/usbhost/usbhost_local_socket.hpp"
#include "adapters/usbhost/usbhost_messages.hpp"
#include "adapters/usbhost/usbhost_session.hpp"

namespace qvn::adapters::usbhost {

using application::Diagnostics;
using application::TunerError;

/// @brief The site the lines of the bridge client name.
inline constexpr std::string_view site = "usbhost.bridge";

/// @brief Protocol version this client speaks.
inline constexpr int bridge_protocol = 3;

/// @brief Connects one role and greets the bridge with the protocol version.
/// @param socket Socket to connect.
/// @param path Bridge socket path.
/// @param role `control` or `stream`.
/// @param diagnostics Takes the line written on a refused protocol.
/// @param refusal Receives the answer of a busy bridge; may be null.
/// @return Success; `gone` when absent, `busy` when the role is held, `failed` otherwise.
inline std::expected<void, TunerError> greet(LocalSocket& socket, const std::string& path, std::string_view role, Diagnostics& diagnostics,
    Json* refusal = nullptr)
{
    if (!socket.connect(path)) {
        return std::unexpected(TunerError::gone);
    }
    const auto deadline = Clock::now() + control_wait;
    if (!socket.send(Json{{"protocol", bridge_protocol}, {"role", role}}, deadline)) {
        return std::unexpected(TunerError::gone);
    }
    const auto message = socket.line(deadline);
    if (!message || !message->contains("protocol") || (*message)["protocol"] != bridge_protocol) {
        diagnostics.warning(site, "The bridge did not accept protocol version {}.", bridge_protocol);
        return std::unexpected(TunerError::failed);
    }
    if (message->contains("ok") && (*message)["ok"] == true && message->contains("server") && (*message)["server"] == "qvnusbdvb") {
        return {};
    }
    if (message->contains("error") && ((*message)["error"] == "control.busy" || (*message)["error"] == "stream.busy")) {
        if (refusal != nullptr) {
            *refusal = *message;
        }
        return std::unexpected(TunerError::busy);
    }
    return std::unexpected(TunerError::failed);
}

} // namespace qvn::adapters::usbhost

namespace qvn::adapters {

using namespace usbhost;

/// @brief Control and stream sockets of a session.
struct UsbHostSession::Connection {
    /// @brief Makes the connection, not yet connected.
    /// @param diagnostics Takes the lines; it outlives the connection.
    explicit Connection(Diagnostics& diagnostics) noexcept : diagnostics_(diagnostics) {}

    /// @brief The socket of the commands and their answers.
    LocalSocket control;
    /// @brief The socket of the transport stream.
    LocalSocket stream;
    /// @brief The number of the last command sent.
    std::uint64_t next_id = 0;
    /// @brief Whether the bridge told that it closed the stream.
    bool stream_closed = false;

    /// @brief Sends a command and waits for its answer.
    /// @param message Command; receives the request number.
    /// @return The answer; `gone` when the device was removed or the socket ended, `failed` otherwise.
    [[nodiscard]] std::expected<Json, TunerError> request(Json message)
    {
        const auto deadline = Clock::now() + control_wait;
        const auto id = ++next_id;
        message["id"] = id;
        if (!control.send(message, deadline)) {
            return std::unexpected(TunerError::gone);
        }
        while (Clock::now() <= deadline) {
            const auto reply = control.line(deadline);
            if (!reply) {
                return std::unexpected(control.ended() ? TunerError::gone : TunerError::failed);
            }
            if (reply->contains("id") && (*reply)["id"].is_number_unsigned() && (*reply)["id"].get<std::uint64_t>() < id) {
                // The answer to a request that gave up waiting.
                continue;
            }
            if (reply->contains("event")) {
                if ((*reply)["event"] == "stream.closed") {
                    stream_closed = true;
                    report_closure(*reply);
                }
                continue;
            }
            if (!reply->contains("id") || (*reply)["id"] != id || !reply->contains("ok")) {
                diagnostics_.debug(site, "The bridge answered out of turn or without a verdict.");
                return std::unexpected(TunerError::failed);
            }
            if ((*reply)["ok"] == true) {
                return *reply;
            }
            const bool removed = reply->contains("error") && (*reply)["error"] == "device.removed";
            diagnostics_.debug(site, "The bridge refused the command: {}.", removed ? "device.removed" : "other");
            return std::unexpected(removed ? TunerError::gone : TunerError::failed);
        }
        diagnostics_.debug(site, "The bridge gave no answer within the wait.");
        return std::unexpected(TunerError::failed);
    }

private:
    /// @brief The reasons the bridge gives for closing a stream, and the level each is written at.
    static constexpr std::array<std::pair<std::string_view, application::DiagnosticLevel>, 3> closure_reasons{{
        {"slow_consumer", application::DiagnosticLevel::warning},
        {"unexpected_data", application::DiagnosticLevel::warning},
        {"client_left", application::DiagnosticLevel::debug}}};

    /// @brief Writes why the bridge closed the stream, at the level the reason asks.
    /// @param event The `stream.closed` event.
    void report_closure(const Json& event) const
    {
        const auto reason = event.find("reason");
        if (reason == event.end() || !reason->is_string()) {
            diagnostics_.debug(site, "The bridge closed the stream and gave no reason.");
            return;
        }
        const std::string_view text = reason->get_ref<const std::string&>();
        const auto known = std::ranges::find_if(closure_reasons, [text](const auto& row) { return text == row.first; });
        if (known == closure_reasons.end()) {
            diagnostics_.warning(site, "The bridge closed the stream for a reason this client does not know.");
            return;
        }
        diagnostics_.say(known->second, site, "The bridge closed the stream: {}.", known->first);
    }

    Diagnostics& diagnostics_;
};

} // namespace qvn::adapters
