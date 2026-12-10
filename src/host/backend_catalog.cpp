#include "qvntuner/catalog.hpp"

#include <utility>

#include "domain/contract.hpp"
#include "host/built_in_backends.hpp"
#include "host/session_opener.hpp"

namespace qvntuner {

/// @brief Holds the opener of the build, which holds its catalogue.
struct BackendCatalog::State {
    explicit State(qvn::session::BackendCatalogue catalogue) : opener(std::move(catalogue)) {}
    qvn::host::SessionOpener opener;
};

namespace {

/// @brief Fills the catalogue of the build; a duplicate name is a defect that stops the program.
qvn::session::BackendCatalogue built_in()
{
    qvn::session::BackendCatalogue catalogue;
    const auto composed = qvn::host::BuiltInBackends().add_to(catalogue);
    QVN_EXPECTS(composed.has_value());
    return catalogue;
}

} // namespace

BackendCatalog::BackendCatalog() : state_(std::make_shared<const State>(built_in())) {}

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