#pragma once

#include <cstdint>
#include <expected>
#include <memory>
#include <string>
#include <string_view>

#include "application/diagnostics.hpp"

namespace qvn::application {

/// @brief Names why a frontend did not start.
enum class FrontendError {
    /// @brief The address or port could not be bound.
    bind_failed,
    /// @brief The frontend is already serving.
    already_started,
};

/// @brief Gets the stable code of a frontend failure.
/// @param error The failure.
/// @return A lowercase, dot-separated code.
[[nodiscard]] constexpr std::string_view code_of(FrontendError error) noexcept
{
    switch (error) {
    case FrontendError::bind_failed:
        return "frontend.bind_failed";
    case FrontendError::already_started:
        return "frontend.already_started";
    }
    return "frontend.unknown";
}

/// @brief Serves a protocol through a common, non-overridable lifecycle.
/// @details The class is a base and cannot be made on its own: a protocol provides its name for the lines it writes, `bind`, which
/// opens its transport and gives the port, and `shutdown`, which closes it. `start` and `stop` are the same for every protocol, and
/// so are the lines about them.
class ListenerLifecycle {
public:
    virtual ~ListenerLifecycle() = default;
    ListenerLifecycle(const ListenerLifecycle&) = delete;
    ListenerLifecycle& operator=(const ListenerLifecycle&) = delete;

    /// @brief Binds the address and serves on a thread of its own.
    /// @param host The address to bind, such as "127.0.0.1".
    /// @param port The port, or zero for any free one.
    /// @return The port bound, or why the frontend did not start.
    [[nodiscard]] std::expected<std::uint16_t, FrontendError> start(const std::string& host, std::uint16_t port);

    /// @brief Stops serving and waits for the serving thread; does nothing when not started.
    void stop();

protected:
    /// @brief Makes a frontend that writes its lines to a diagnostics port.
    /// @param diagnostics The port of the host.
    /// @details Precondition: the port is not null.
    explicit ListenerLifecycle(std::shared_ptr<Diagnostics> diagnostics);

    /// @brief Gets the name the frontend is logged by.
    /// @return A short constant name.
    [[nodiscard]] virtual std::string_view name() const = 0;

    /// @brief Gets the port of the host.
    /// @return The port, which never throws and never changes the answer of a request.
    [[nodiscard]] Diagnostics& diagnostics() const noexcept { return *diagnostics_; }

    /// @brief Binds and starts the protocol transport.
    /// @param host The address to bind, as `start` was given it.
    /// @param port The port, or zero for any free one.
    /// @return The port bound, or `FrontendError::bind_failed` when the transport could not be opened.
    [[nodiscard]] virtual std::expected<std::uint16_t, FrontendError> bind(const std::string& host, std::uint16_t port) = 0;

    /// @brief Stops the protocol transport and waits for its serving thread; called only after a successful bind.
    virtual void shutdown() = 0;

private:
    /// @brief The port of the host.
    std::shared_ptr<Diagnostics> diagnostics_;
    /// @brief Whether the frontend serves.
    bool started_ = false;
};

} // namespace qvn::application
