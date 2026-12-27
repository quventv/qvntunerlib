#include "application/guide_store.hpp"

#include <algorithm>
#include <limits>
#include <utility>

namespace qvn::application {

namespace {

/// @brief Determines whether two events cannot both be true of one service.
/// @param one An event.
/// @param other Another event of the same service.
/// @return True when they share at least half of the shorter one; neighbours that touch by a few minutes do not.
[[nodiscard]] bool contend(const GuideEvent& one, const GuideEvent& other) noexcept
{
    const auto shared = std::min(one.starts + one.lasts, other.starts + other.lasts) - std::max(one.starts, other.starts);
    return shared > std::chrono::seconds::zero() && shared * 2 >= std::min(one.lasts, other.lasts);
}

} // namespace

GuideStore::GuideStore(std::size_t capacity, Telemetry& telemetry) : capacity_(capacity), telemetry_(telemetry) {}

GuidePutResult GuideStore::put(GuideEvent event, std::chrono::sys_seconds now)
{
    constexpr auto longest = std::chrono::hours(99) + std::chrono::minutes(59) + std::chrono::seconds(59);
    if (event.lasts > longest || !event.has_xmltv_time()) {
        report_invalid();
        return GuidePutResult::invalid;
    }
    if (event.starts + event.lasts <= now) { return GuidePutResult::expired; }

    const Key key(event.original_network, event.transport_stream, event.service.value(), event.event);
    std::unique_lock lock(mutex_);
    const bool displaced = drop_displaced(key, event, now);
    const auto kept = events_.find(key);
    if (kept != events_.end()) {
        kept->second.at = now;
        const bool changed = *kept->second.event != event;
        if (changed) { kept->second.event = std::make_shared<const GuideEvent>(std::move(event)); }
        if (changed || displaced) { revision_.fetch_add(1, std::memory_order_release); }
        return GuidePutResult::stored;
    }
    if (events_.size() >= capacity_) {
        sweep(now);
    }
    if (events_.size() >= capacity_) {
        lock.unlock();
        capacity_refusals_.fetch_add(1, std::memory_order_relaxed);
        if (!capacity_reported_.test_and_set()) {
            warn("guide.capacity", "Guide event capacity reached.");
        }
        return GuidePutResult::capacity_full;
    }
    events_.emplace(key, Announced{std::make_shared<const GuideEvent>(std::move(event)), now});
    revision_.fetch_add(1, std::memory_order_release);
    return GuidePutResult::stored;
}

void GuideStore::report_invalid() const noexcept
{
    if (!invalid_reported_.test_and_set()) { warn("guide.invalid", "Invalid guide event refused."); }
}

void GuideStore::warn(std::string_view site, std::string_view message) const noexcept
{
    try { telemetry_.report(TelemetryLevel::warning, site, message); }
    catch (...) { refused_reports_.fetch_add(1, std::memory_order_relaxed); }
}

std::vector<GuideEvent> GuideStore::events() const
{
    const std::scoped_lock lock(mutex_);
    std::vector<GuideEvent> copy;
    copy.reserve(events_.size());
    for (const auto& [key, kept] : events_) {
        copy.push_back(*kept.event);
    }
    return copy;
}

void GuideStore::visit(const std::function<void(const GuideEvent&)>& each) const
{
    Held held;
    {
        const std::scoped_lock lock(mutex_);
        held.reserve(events_.size());
        for (const auto& [key, kept] : events_) { held.push_back(kept.event); }
    }
    for (const auto& event : held) { each(*event); }
}

void GuideStore::visit_service(const domain::ServiceIdentity& service, const std::function<void(const GuideEvent&)>& each) const
{
    const auto [first, last] = keys_of(service.original_network, service.transport_stream, service.service.value());
    Held held;
    {
        const std::scoped_lock lock(mutex_);
        for (auto at = events_.lower_bound(first), end = events_.upper_bound(last); at != end; ++at) { held.push_back(at->second.event); }
    }
    for (const auto& event : held) { each(*event); }
}

std::size_t GuideStore::size() const
{
    const std::scoped_lock lock(mutex_);
    return events_.size();
}

std::pair<GuideStore::Key, GuideStore::Key> GuideStore::keys_of(std::uint16_t network, std::uint16_t stream, std::uint16_t service) noexcept
{
    return {Key(network, stream, service, 0), Key(network, stream, service, std::numeric_limits<std::uint16_t>::max())};
}

bool GuideStore::drop_displaced(const Key& key, const GuideEvent& event, std::chrono::sys_seconds now)
{
    const auto [first, last] = keys_of(std::get<0>(key), std::get<1>(key), std::get<2>(key));
    bool dropped = false;
    for (auto at = events_.lower_bound(first), end = events_.upper_bound(last); at != end;) {
        const auto& [other, kept] = *at;
        if (other != key && now - kept.at > silence_before_displacement && contend(event, *kept.event)) {
            at = events_.erase(at);
            dropped = true;
        } else {
            ++at;
        }
    }
    return dropped;
}

void GuideStore::sweep(std::chrono::sys_seconds now)
{
    constexpr auto interval = std::chrono::minutes(1);
    if (swept_ && now >= *swept_ &&
        (*swept_ > std::chrono::sys_seconds::max() - interval || now < *swept_ + interval)) {
        return;
    }
    swept_ = now;
    std::erase_if(events_, [now](const auto& entry) { return entry.second.event->starts + entry.second.event->lasts <= now; });
}

} // namespace qvn::application
