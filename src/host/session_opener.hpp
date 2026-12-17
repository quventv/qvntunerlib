#pragma once

#include <chrono>
#include <expected>
#include <memory>
#include <utility>

#include <spdlog/logger.h>

#include "application/band_plan_registry.hpp"
#include "application/carrier_plan.hpp"
#include "application/device_quirks.hpp"
#include "application/log_failure_counter.hpp"
#include "application/satip_frontend_factory.hpp"
#include "qvntuner/error.hpp"
#include "qvntuner/session.hpp"
#include "session/backend_catalogue.hpp"

namespace qvn::host {

/// @brief What a host brings of its own to the opening of a session: its log, the plans it already read and the tables it holds.
struct HostParts {
    /// @brief The logger of the host, behind the sinks it chose.
    std::shared_ptr<spdlog::logger> log;
    /// @brief Counts the lines the logger failed to write; the health of the native interface reads it.
    std::shared_ptr<application::LogFailureCounter<>> failures;
    /// @brief The plan table in effect.
    std::shared_ptr<const application::BandPlanRegistry> plans;
    /// @brief The plan a scan asks when none is named, when it is not one of the table; none takes the one the options name.
    std::shared_ptr<const application::CarrierPlan> carrier_plan;
    /// @brief The quirks laid over the probe of the platform; none for none.
    std::shared_ptr<const application::DeviceQuirkTable> quirks;
    /// @brief How long a refresh of the guide reads each carrier.
    std::chrono::milliseconds guide_dwell{20000};
};

/// @brief Opens sessions over the backends of a catalogue, with what a host gives them: the log of the caller, the data
/// folder, the platform's probe and the system clocks.
/// @details The catalogue is the one that lists the names, so a name that is listed is made here and a name that is not is
/// `Error::unknown_backend`. The options are checked before a backend is made.
class SessionOpener final {
public:
    /// @brief Makes the opener of a catalogue.
    /// @param backends The backends; the opener keeps its own copy. A backend it records as absent is `Error::backend_unavailable` when
    /// asked for, and each session that is opened writes why it is absent, at the level of a warning.
    /// @param satip_frontends Makes the SAT>IP frontends the sessions lend to their servers; null opens sessions with none.
    explicit SessionOpener(session::BackendCatalogue backends, std::shared_ptr<const application::SatIpFrontendFactory> satip_frontends) noexcept
        : catalogue_(std::move(backends)), satip_frontends_(std::move(satip_frontends)) {}

    /// @brief Gets the catalogue the opener opens from.
    /// @return The catalogue.
    [[nodiscard]] const session::BackendCatalogue& catalogue() const noexcept { return catalogue_; }

    /// @brief Opens a session.
    /// @param options What the session is made from.
    /// @return The session, or the refusal of the options, of the catalogue or of the assembly.
    [[nodiscard]] std::expected<qvntuner::Session, qvntuner::Error> open(const qvntuner::Options& options) const;

    /// @brief Opens a session with the log, the plans and the tables a host holds, in place of the ones the options make.
    /// @param options What the session is made from; `log` and `plan_table` are not read, and `plan` is read only when the parts hold no carrier plan.
    /// @param parts What the host brings.
    /// @return The session, or the refusal of the options, of the catalogue or of the assembly.
    /// @pre The logger, the counter and the plan table of the parts are not null.
    [[nodiscard]] std::expected<qvntuner::Session, qvntuner::Error> open(const qvntuner::Options& options, const HostParts& parts) const;

private:
    /// @brief Opens a session from options that were already checked.
    /// @param options What the session is made from.
    /// @param parts What the host brings.
    /// @return The session, or the refusal of the catalogue or of the assembly.
    [[nodiscard]] std::expected<qvntuner::Session, qvntuner::Error> open_checked(const qvntuner::Options& options, const HostParts& parts) const;

    /// @brief The backends sessions are opened over.
    session::BackendCatalogue catalogue_;
    /// @brief Makes the SAT>IP frontends the sessions lend to their servers.
    std::shared_ptr<const application::SatIpFrontendFactory> satip_frontends_;
};

} // namespace qvn::host