#include "application/guide_store.hpp"

#include <utility>

namespace qvn::application {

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
    const auto kept = events_.find(key);
    if (kept != events_.end()) {
        if (*kept->second == event) { return GuidePutResult::stored; }
        kept->second = std::make_shared<const GuideEvent>(std::move(event));
        revision_.fetch_add(1, std::memory_order_release);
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
    events_.emplace(key, std::make_shared<const GuideEvent>(std::move(event)));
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
    for (const auto& [key, event] : events_) {
        copy.push_back(*event);
    }
    return copy;
}

void GuideStore::visit(const std::function<void(const GuideEvent&)>& each) const
{
    Held held;
    {
        const std::scoped_lock lock(mutex_);
        held.reserve(events_.size());
        for (const auto& [key, event] : events_) { held.push_back(event); }
    }
    for (const auto& event : held) { each(*event); }
}

void GuideStore::visit_service(const domain::ServiceIdentity& service, const std::function<void(const GuideEvent&)>& each) const
{
    const auto network = service.original_network;
    const auto stream = service.transport_stream;
    const auto number = service.service.value();
    Held held;
    {
        const std::scoped_lock lock(mutex_);
        for (auto at = events_.lower_bound(Key(network, stream, number, 0)); at != events_.end(); ++at) {
            const auto& [key, event] = *at;
            if (std::get<0>(key) != network || std::get<1>(key) != stream || std::get<2>(key) != number) { break; }
            held.push_back(event);
        }
    }
    for (const auto& event : held) { each(*event); }
}

std::size_t GuideStore::size() const
{
    const std::scoped_lock lock(mutex_);
    return events_.size();
}

void GuideStore::sweep(std::chrono::sys_seconds now)
{
    constexpr auto interval = std::chrono::minutes(1);
    if (swept_ && now >= *swept_ &&
        (*swept_ > std::chrono::sys_seconds::max() - interval || now < *swept_ + interval)) {
        return;
    }
    swept_ = now;
    std::erase_if(events_, [now](const auto& entry) { return entry.second->starts + entry.second->lasts <= now; });
}

} // namespace qvn::application
