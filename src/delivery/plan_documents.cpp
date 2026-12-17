#include "delivery/plan_documents.hpp"

#include <concepts>
#include <format>
#include <ranges>
#include <string_view>
#include <vector>

#include "delivery/json_text.hpp"

namespace qvn::delivery {

namespace {

/// @brief Writes a list of texts as a JSON array of strings.
/// @param texts The texts.
/// @return The array.
template <std::ranges::input_range Range>
    requires std::convertible_to<std::ranges::range_reference_t<const Range&>, std::string_view>
std::string strings(const Range& texts)
{
    JsonArray document;
    for (const auto& text : texts) { document.add(JsonText().quoted(std::string_view(text))); }
    return std::move(document).close();
}

} // namespace

std::string PlanDocuments::list(std::span<const application::PlanSummary> plans, std::chrono::milliseconds lock_wait) const
{
    JsonArray document;
    for (const auto& plan : plans) {
        std::vector<std::string_view> systems;
        for (const auto delivery : plan.deliveries) { systems.push_back(application::display_name_of(delivery)); }
        document.add(std::format(R"({{"name":{},"title":{},"countries":{},"systems":{},"carriers":{},"estimatedSeconds":{}}})",
            JsonText().quoted(plan.name), JsonText().quoted(plan.description.title), strings(plan.description.countries), strings(systems), plan.groups,
            plan.worst_case(lock_wait).count()));
    }
    return std::move(document).close();
}

} // namespace qvn::delivery
