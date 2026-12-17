#include "application/guide_now.hpp"

#include <map>
#include <utility>

#include "domain/service_identity.hpp"

namespace qvn::application {

namespace {

/// @brief Holds the two events a channel answers with.
struct OnAir {
    /// @brief The event that started last among those on the air, or none.
    std::optional<GuideEvent> now;
    /// @brief The event with the earliest start after the instant, or none.
    std::optional<GuideEvent> next;
};

/// @brief Offers the events of a span to a reader that visits a source.
class SpanEvents final : public GuideEventSource {
public:
    /// @brief Offers the events of a span.
    /// @param events The events, which outlive this object.
    explicit SpanEvents(std::span<const GuideEvent> events) noexcept : events_(events) {}

    /// @inheritdoc
    [[nodiscard]] std::vector<GuideEvent> events() const override { return {events_.begin(), events_.end()}; }

    /// @inheritdoc
    void visit(const std::function<void(const GuideEvent&)>& each) const override
    {
        for (const auto& event : events_) { each(event); }
    }

    /// @inheritdoc
    void report_invalid() const noexcept override {}

private:
    std::span<const GuideEvent> events_;
};

/// @brief Keeps the better of the events a service has had so far, for an instant.
/// @param answer What the service holds.
/// @param event The event that came next.
/// @param at The instant.
void consider(OnAir& answer, const GuideEvent& event, std::chrono::sys_seconds at)
{
    if (event.starts <= at && at < event.starts + event.lasts) {
        if (!answer.now || event.starts > answer.now->starts) { answer.now = event; }
    } else if (event.starts > at && (!answer.next || event.starts < answer.next->starts)) {
        answer.next = event;
    }
}

} // namespace

std::vector<ChannelNow> GuideNowReader::read(std::span<const NumberedService> lineup, std::span<const GuideEvent> events,
    std::chrono::sys_seconds at) const
{
    return read_from(lineup, SpanEvents(events), at);
}

std::vector<ChannelNow> GuideNowReader::read_from(std::span<const NumberedService> lineup, const GuideEventSource& source, std::chrono::sys_seconds at) const
{
    std::map<domain::ServiceIdentity, OnAir> held;
    for (const auto& channel : lineup) { held.try_emplace(channel.service.identity()); }
    source.visit([&](const GuideEvent& event) {
        if (event.lasts <= std::chrono::seconds::zero()) { return; }
        if (const auto found = held.find(event.identity()); found != held.end()) { consider(found->second, event, at); }
    });
    std::vector<ChannelNow> answers;
    answers.reserve(lineup.size());
    for (const auto& channel : lineup) {
        const auto& answer = held.at(channel.service.identity());
        answers.push_back({channel, answer.now, answer.next});
    }
    return answers;
}

} // namespace qvn::application