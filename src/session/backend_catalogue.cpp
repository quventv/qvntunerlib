#include "session/backend_catalogue.hpp"

#include <utility>

namespace qvn::session {

bool BackendCatalogue::add(std::string name, Maker maker)
{
    if (name.empty() || !maker) { return false; }
    return makers_.try_emplace(std::move(name), std::move(maker)).second;
}

std::expected<std::unique_ptr<application::TunerBackend>, BackendRefusal> BackendCatalogue::make(std::string_view name,
    application::BackendRequest request) const
{
    const auto maker = makers_.find(name);
    if (maker == makers_.end()) { return std::unexpected(BackendRefusal::unknown); }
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