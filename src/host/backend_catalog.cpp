#include "qvntuner/catalog.hpp"

#include <memory>
#include <utility>

#include "application/satip_frontend_factory.hpp"
#include "domain/contract.hpp"
#include "host/built_in_backends.hpp"
#include "host/library_logger.hpp"
#include "host/session_opener.hpp"

namespace qvntuner {

/// @brief Holds the opener of the build, which holds its catalogue.
struct BackendCatalog::State {
    /// @brief Holds the catalogue the opener opens sessions from.
    /// @param catalogue The catalogue of the backends.
    /// @param satip_frontends The maker of the SAT>IP frontends, or null.
    State(qvn::session::BackendCatalogue catalogue, std::shared_ptr<const qvn::application::SatIpFrontendFactory> satip_frontends)
        : opener(std::move(catalogue), std::move(satip_frontends)) {}

    /// @brief Opens the sessions.
    qvn::host::SessionOpener opener;
};

BackendCatalog::BackendCatalog()
{
    qvn::session::BackendCatalogue catalogue;
    // A name added twice stops the program.
    const qvn::host::BuiltInBackends built_in(qvn::host::LibraryLogger().capped());
    const auto composed = built_in.add_to(catalogue, {}, qvn::host::Composition::lenient);
    QVN_EXPECTS(composed.has_value());
    state_ = std::make_shared<const State>(std::move(catalogue), built_in.satip_frontends());
}

BackendCatalog::BackendCatalog(const BackendCatalog& other) noexcept = default;
BackendCatalog::BackendCatalog(BackendCatalog&& other) noexcept = default;
BackendCatalog& BackendCatalog::operator=(const BackendCatalog& other) noexcept = default;
BackendCatalog& BackendCatalog::operator=(BackendCatalog&& other) noexcept = default;
BackendCatalog::~BackendCatalog() = default;

std::vector<std::string> BackendCatalog::names() const
{
    QVN_EXPECTS(state_ != nullptr);
    return state_->opener.catalogue().names();
}

bool BackendCatalog::holds(std::string_view name) const
{
    QVN_EXPECTS(state_ != nullptr);
    return state_->opener.catalogue().holds(name);
}

std::expected<Session, Error> BackendCatalog::open(const Options& options) const
{
    QVN_EXPECTS(state_ != nullptr);
    return state_->opener.open(options);
}

} // namespace qvntuner
