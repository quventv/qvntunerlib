#pragma once

#include <expected>
#include <memory>

#include "qvntuner/error.hpp"
#include "qvntuner/server.hpp"
#include "session/roles.hpp"

namespace qvntuner {

/// @brief Serves the SAT>IP frontend of a session when the build has one.
/// @details The server never asks whether the build holds the frontend: it holds a service, and the build chose which one.
class SatIpService {
public:
    virtual ~SatIpService() = default;

    /// @brief Starts the frontend when the options ask for it, with its description and its announcement.
    /// @param roles The roles of the session served.
    /// @param options The options of the server.
    /// @return Nothing, also when the options do not ask for SAT>IP, or `Error::invalid_option` when they do and the build or the
    /// session cannot serve it or the carrier plan has no system SAT>IP offers, or `Error::listen_failed`.
    [[nodiscard]] virtual std::expected<void, Error> start(const qvn::session::Roles& roles, const ServerOptions& options) = 0;

protected:
    SatIpService() = default;
    SatIpService(const SatIpService&) = default;
    SatIpService& operator=(const SatIpService&) = default;
};

/// @brief Makes the SAT>IP service this build has: the one that serves, or the one that refuses to be asked for it.
class SatIpServiceMaker final {
public:
    /// @brief Makes the service.
    /// @return The service.
    [[nodiscard]] std::unique_ptr<SatIpService> make() const;
};

} // namespace qvntuner
