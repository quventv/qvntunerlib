#include "application/plan_options.hpp"

#include <algorithm>
#include <utility>

namespace qvn::application {

std::expected<PlanOptions, BandPlanError> PlanOptions::parse(std::span<const std::string_view> fields)
{
    if (fields.size() > max_options) { return std::unexpected(BandPlanError::range); }
    std::vector<Option> options;
    options.reserve(fields.size());
    for (const auto field : fields) {
        const auto equals = field.find('=');
        if (equals == std::string_view::npos || equals == 0 || equals + 1 == field.size()) {
            return std::unexpected(BandPlanError::syntax);
        }
        const auto key = field.substr(0, equals);
        const auto text = field.substr(equals + 1);
        if (!std::ranges::all_of(key, [](char each) { return each >= 'a' && each <= 'z'; }) ||
            std::ranges::any_of(options, [key](const Option& each) { return each.key == key; })) {
            return std::unexpected(BandPlanError::syntax);
        }
        if (text.size() > max_text_length) { return std::unexpected(BandPlanError::range); }
        options.push_back({key, text, false});
    }
    return PlanOptions(std::move(options));
}

std::optional<std::string_view> PlanOptions::take(std::string_view key) noexcept
{
    const auto found = std::ranges::find(options_, key, &Option::key);
    if (found == options_.end()) { return std::nullopt; }
    found->read = true;
    return found->text;
}

std::vector<std::string_view> PlanOptions::unread() const
{
    std::vector<std::string_view> keys;
    for (const auto& option : options_) {
        if (!option.read) { keys.push_back(option.key); }
    }
    return keys;
}

} // namespace qvn::application
