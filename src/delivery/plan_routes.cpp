#include "delivery/plan_routes.hpp"

#include <utility>

#include "delivery/json_reply.hpp"
#include "delivery/plan_documents.hpp"
#include "domain/contract.hpp"

namespace qvn::delivery {

namespace {

/// @brief The path of the plans.
constexpr std::string_view path = "/api/v1/scan/plans";

} // namespace

PlanRoutes::PlanRoutes(const application::BandPlanRegistry& plans, std::chrono::milliseconds lock_wait, std::shared_ptr<application::Diagnostics> diagnostics)
    : plans_(plans), lock_wait_(lock_wait), diagnostics_(std::move(diagnostics))
{
    QVN_EXPECTS(diagnostics_ != nullptr);
}

void PlanRoutes::mount(httplib::Server& server, const BearerToken&)
{
    server.Get(std::string(path), [this](const httplib::Request&, httplib::Response& response) {
        const auto summaries = plans_.summaries();
        diagnostics_->debug("plans.served", "The plans were served: {}.", summaries.size());
        JsonReply(response).document(PlanDocuments().list(summaries, lock_wait_));
    });
}

std::optional<std::string_view> PlanRoutes::log_route(const httplib::Request& request) const
{
    if (request.path == path) { return path; }
    return std::nullopt;
}

} // namespace qvn::delivery
