#include "application/guide_now.hpp"

#include <map>
#include <utility>

#include "domain/service_identity.hpp"

namespace qvn::application {

namespace {

/// @brief Holds the events of each service the line-up names, as they were announced.
using EventsByService = std::map<domain::ServiceIdentity, std::vector<const GuideEvent*>>;

/// @brief Holds the two events a channel answers with.
struct OnAir {
    /// @brief The event that started last among those on the air, or null.
    const GuideEvent* now = nullptr;
    /// @brief The event with the earliest start after the instant, or null.
    const GuideEvent* next = nullptr;
};

/// @brief Groups the events of the services the line-up holds, leaving out the ones with no length.
/// @param lineup The channels.
/// @param events The events.
/// @return The events of each service of the line-up; a service with none has an empty list.
EventsByService indexed(std::span<const NumberedService> lineup, std::span<const GuideEvent> events)
{
    EventsByService index;
    for (const auto& channel : lineup) { index.try_emplace(channel.service.identity()); }
    for (const auto& event : events) {
        if (event.lasts <= std::chrono::seconds::zero()) { continue; }
        if (const auto found = index.find(event.identity()); found != index.end()) { found->second.push_back(&event); }
    }
    return index;
}

/// @brief Chooses the event on the air and the one that follows.
/// @param listed The events of one service.
/// @param at The instant.
/// @return The two events.
OnAir chosen(const std::vector<const GuideEvent*>& listed, std::chrono::sys_seconds at)
{
    OnAir answer;
    for (const GuideEvent* event : listed) {
        if (event->starts <= at && at < event->starts + event->lasts) {
            if (!answer.now || event->starts > answer.now->starts) { answer.now = event; }
        } else if (event->starts > at && (!answer.next || event->starts < answer.next->starts)) {
            answer.next = event;
        }
    }
    return answer;
}

/// @brief Copies an event when there is one.
/// @param event The event, or null.
/// @return The copy, or none.
std::optional<GuideEvent> copied(const GuideEvent* event)
{
    return event ? std::optional<GuideEvent>(*event) : std::nullopt;
}

} // namespace

std::vector<ChannelNow> GuideNowReader::read(std::span<const NumberedService> lineup, std::span<const GuideEvent> events,
    std::chrono::sys_seconds at) const
{
    const auto index = indexed(lineup, events);
    std::vector<ChannelNow> answers;
    answers.reserve(lineup.size());
    for (const auto& channel : lineup) {
        const auto answer = chosen(index.at(channel.service.identity()), at);
        answers.push_back({channel, copied(answer.now), copied(answer.next)});
    }
    return answers;
}

} // namespace qvn::application
