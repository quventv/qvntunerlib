#include "session/backend_catalogue.hpp"

#include <algorithm>
#include <utility>

namespace qvn::session {

bool BackendCatalogue::add(std::string name, const Maker& maker)
{
    if (name.empty() || !maker) { return false; }
    return makers_.try_emplace(std::move(name), maker).second;
}

bool BackendCatalogue::record_absence(std::string name, std::string reason)
{
    if (name.empty() || makers_.contains(name)) { return false; }
    if (std::ranges::any_of(absences_, [&](const Absence& each) { return each.name == name; })) { return false; }
    absences_.push_back({std::move(name), std::move(reason)});
    return true;
}

std::expected<std::unique_ptr<application::TunerBackend>, BackendRefusal> BackendCatalogue::make(std::string_view name,
    application::BackendRequest request) const
{
    const auto maker = makers_.find(name);
    if (maker == makers_.end()) {
        const bool absent = std::ranges::any_of(absences_, [&](const Absence& each) { return each.name == name; });
        return std::unexpected(absent ? BackendRefusal::not_made : BackendRefusal::unknown);
    }
    auto backend = maker->second(std::move(request));
    if (!backend) { return std::unexpected(BackendRefusal::not_made); }
    return backend;
}

bool BackendCatalogue::holds(std::string_view name) const
{
    return makers_.contains(name);
}

std::vector<std::string> BackendCatalogue::names() const
{
    std::vector<std::string> held;
    held.reserve(makers_.size());
    for (const auto& [name, maker] : makers_) { held.push_back(name); }
    return held;
}

std::string BackendCatalogue::listing() const
{
    std::string text;
    for (const auto& [name, maker] : makers_) { text += (text.empty() ? "" : ", ") + name; }
    return text;
}

} // namespace qvn::session