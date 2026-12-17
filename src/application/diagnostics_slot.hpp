#pragma once

#include "application/diagnostics.hpp"
#include "application/silent_diagnostics.hpp"

namespace qvn::application {

/// @brief Holds the port a component writes to, which is silent until one is given.
class DiagnosticsSlot final {
public:
    /// @brief Makes a slot that drops every line until a port is given.
    DiagnosticsSlot() = default;
    DiagnosticsSlot(const DiagnosticsSlot&) = delete;
    DiagnosticsSlot& operator=(const DiagnosticsSlot&) = delete;

    /// @brief Sends the lines written from now on to a port.
    /// @param diagnostics The port; it outlives the slot.
    void use(Diagnostics& diagnostics) noexcept { port_ = &diagnostics; }

    /// @brief Drops the lines written from now on.
    void silence() noexcept { port_ = &quiet_; }

    /// @brief Gets the port in use.
    /// @return The port given, or one that drops every line.
    [[nodiscard]] Diagnostics& port() const noexcept { return *port_; }

private:
    SilentDiagnostics quiet_;
    Diagnostics* port_ = &quiet_;
};

} // namespace qvn::application
