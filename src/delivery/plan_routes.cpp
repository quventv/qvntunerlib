#include "delivery/plan_routes.hpp"

#include <concepts>
#include <format>
#include <ranges>
#include <utility>
#include <vector>

#include "delivery/json_reply.hpp"
#include "delivery/json_text.hpp"
#include "domain/contract.hpp"

namespace qvn::delivery {

namespace {

constexpr std::string_view path = "/api/v1/scan/plans";

/// @brief Writes a list of texts as a JSON array of strings.
/// @param texts The texts.
/// @return The array.
template <std::ranges::input_range Range>
    requires std::convertible_to<std::ranges::range_reference_t<const Range&>, std::string_view>
std::string strings(const Range& texts)
{
    std::string document = "[";
    for (const auto& text : texts) { document += (document.size() > 1 ? "," : "") + JsonText().quoted(std::string_view(text)); }
    return document + ']';
}

} // namespace

std::string PlanDocuments::list(std::span<const application::PlanSummary> plans, std::chrono::milliseconds lock_wait) const
{
    std::string document = "[";
    for (const auto& plan : plans) {
        std::vector<std::string_view> systems;
        for (const auto delivery : plan.deliveries) { systems.push_back(application::display_name_of(delivery)); }
        document += std::format(R"({}{{"name":{},"title":{},"countries":{},"systems":{},"carriers":{},"estimatedSeconds":{}}})", document.size() > 1 ? "," : "",
            JsonText().quoted(plan.name), JsonText().quoted(plan.description.title), strings(plan.description.countries), strings(systems), plan.groups,
            plan.worst_case(lock_wait).count());
    }
    return document + ']';
}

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