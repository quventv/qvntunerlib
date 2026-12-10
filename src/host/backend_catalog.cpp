#include "qvntuner/catalog.hpp"

#include <utility>

#include "domain/contract.hpp"
#include "host/built_in_backends.hpp"
#include "host/session_opener.hpp"

namespace qvntuner {

/// @brief Holds the opener of the build, which holds its catalogue, and whether the catalogue could be composed whole.
struct BackendCatalog::State {
    State(qvn::session::BackendCatalogue catalogue, bool whole) : opener(std::move(catalogue)), composed(whole) {}
    qvn::host::SessionOpener opener;
    bool composed;
};


BackendCatalog::BackendCatalog()
{
    qvn::session::BackendCatalogue catalogue;
    const bool whole = qvn::host::BuiltInBackends().add_to(catalogue).has_value();
    state_ = std::make_shared<const State>(std::move(catalogue), whole);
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
    if (!state_->composed) { return std::unexpected(Error::backend_unavailable); }
    return state_->opener.open(options);
}

} // namespace qvntuner