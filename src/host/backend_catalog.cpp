#include "qvntuner/catalog.hpp"

#include <utility>

#include "domain/contract.hpp"
#include "host/built_in_backends.hpp"
#include "host/session_opener.hpp"

namespace qvntuner {

/// @brief Holds the opener of the build, which holds its catalogue.
struct BackendCatalog::State {
    State(qvn::session::BackendCatalogue catalogue, qvn::host::Completeness completeness) : opener(std::move(catalogue), completeness) {}
    qvn::host::SessionOpener opener;
};


BackendCatalog::BackendCatalog()
{
    qvn::session::BackendCatalogue catalogue;
    const auto completeness = qvn::host::BuiltInBackends().add_to(catalogue) ? qvn::host::Completeness::whole : qvn::host::Completeness::partial;
    state_ = std::make_shared<const State>(std::move(catalogue), completeness);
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