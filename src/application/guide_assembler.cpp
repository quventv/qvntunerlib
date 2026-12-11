#include "application/guide_assembler.hpp"
#include "application/xml_text.hpp"
#include "domain/event_vocabulary.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <map>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

namespace qvn::application {

namespace {

using EventKey = std::tuple<std::uint16_t, std::uint16_t, std::uint16_t, std::uint16_t>;

std::string channel_of(const GuideEvent& event)
{
    return std::format("{}.{}.{}", event.original_network, event.transport_stream, event.service.value());
}

std::string instant(std::chrono::sys_seconds time)
{
    return std::format("{:%Y%m%d%H%M%S} +0000", time);
}

/// @brief Retains the last event announced for each identifier.
/// @param events The announced events.
/// @return The selected events.
std::vector<const GuideEvent*> announced(std::span<const GuideEvent> events)
{
    std::map<EventKey, const GuideEvent*> latest;
    for (const GuideEvent& event : events) {
        if (event.lasts > std::chrono::seconds::zero()) {
            latest[EventKey(event.original_network, event.transport_stream, event.service.value(), event.event)] = &event;
        }
    }
    std::vector<const GuideEvent*> kept;
    kept.reserve(latest.size());
    for (const auto& [key, event] : latest) {
        kept.push_back(event);
    }
    return kept;
}

std::string programme(const GuideEvent& event, std::string_view channel)
{
    std::string written = std::format("  <programme start=\"{}\" stop=\"{}\" channel=\"{}\">\n    <title>{}</title>\n",
        instant(event.starts), instant(event.starts + event.lasts), channel, XmlText().escaped(event.title));
    const std::string& described = event.details.extended_description.empty() ? event.description : event.details.extended_description;
    if (!described.empty()) {
        written += std::format("    <desc>{}</desc>\n", XmlText().escaped(described));
    }
    const domain::EventVocabulary words;
    std::array<bool, 16> named{};
    for (const auto& nibble : event.details.content) {
        const auto genre = words.genre(nibble.level1);
        if (genre && !std::exchange(named[nibble.level1], true)) {
            written += std::format("    <category>{}</category>\n", XmlText().escaped(*genre));
        }
    }
    if (!event.details.episode_crid.empty()) {
        written += std::format("    <episode-num system=\"crid\">{}</episode-num>\n", XmlText().escaped(event.details.episode_crid));
    }
    if (!event.details.series_crid.empty()) {
        written += std::format("    <episode-num system=\"crid-series\">{}</episode-num>\n", XmlText().escaped(event.details.series_crid));
    }
    for (const auto& rating : event.details.ratings) {
        if (const auto age = words.minimum_age(rating.rating)) {
            written += std::format("    <rating system=\"DVB-{}\">\n      <value>{}+</value>\n    </rating>\n", XmlText().escaped(rating.country.view()), *age);
        }
    }
    written += "  </programme>\n";
    return written;
}

constexpr std::string_view opening = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<tv generator-info-name=\"qvntuner\">\n";

/// @brief Validates the calendar range of every positive event.
/// @param events The events to validate.
/// @return Nothing when valid, or the refusal.
std::expected<void, GuideAssemblyError> validate(std::span<const GuideEvent> events)
{
    for (const auto& event : events) {
        if (event.lasts > std::chrono::seconds::zero() && !event.has_xmltv_time()) {
            return std::unexpected(GuideAssemblyError::time_overflow);
        }
    }
    return {};
}

} // namespace

bool GuideEvent::has_xmltv_time() const noexcept
{
    using namespace std::chrono;
    constexpr sys_seconds first = sys_days(year(1) / 1 / 1);
    constexpr sys_seconds calendar_end = sys_seconds(sys_days(year(9999) / 12 / 31)) + seconds(86399);
    static_assert(first.time_since_epoch().count() == -62135596800LL);
    static_assert(calendar_end.time_since_epoch().count() == 253402300799LL);
    return lasts > seconds::zero() && starts >= first && starts <= calendar_end && lasts <= calendar_end - starts;
}

std::expected<std::string, GuideAssemblyError> GuideAssembler::assemble(std::span<const GuideEvent> events) const
{
    if (const auto checked = validate(events); !checked) { return std::unexpected(checked.error()); }
    std::vector<const GuideEvent*> ordered = announced(events);
    std::ranges::stable_sort(ordered, [](const GuideEvent* left, const GuideEvent* right) {
        return std::tuple(left->original_network, left->transport_stream, left->service.value(), left->starts)
            < std::tuple(right->original_network, right->transport_stream, right->service.value(), right->starts);
    });

    std::string document(opening);
    std::string previous;
    for (const GuideEvent* event : ordered) {
        const std::string channel = channel_of(*event);
        if (channel != previous) {
            document += std::format("  <channel id=\"{}\"/>\n", channel);
            previous = channel;
        }
    }
    for (const GuideEvent* event : ordered) {
        document += programme(*event, channel_of(*event));
    }
    document += "</tv>\n";
    return document;
}

std::expected<std::string, GuideAssemblyError> GuideAssembler::assemble(std::span<const GuideEvent> events, std::span<const GuideChannel> channels) const
{
    if (const auto checked = validate(events); !checked) { return std::unexpected(checked.error()); }
    using ServiceKey = std::tuple<std::uint16_t, std::uint16_t, std::uint16_t>;
    std::map<ServiceKey, const GuideChannel*> listed;
    std::string document(opening);
    for (const GuideChannel& channel : channels) {
        if (listed.try_emplace(ServiceKey(channel.original_network, channel.transport_stream, channel.service.value()), &channel).second) {
            document += std::format("  <channel id=\"{}\">\n    <display-name>{}</display-name>\n  </channel>\n", channel.number,
                XmlText().escaped(channel.name));
        }
    }

    std::vector<std::pair<const GuideChannel*, const GuideEvent*>> ordered;
    for (const GuideEvent* event : announced(events)) {
        const auto channel = listed.find(ServiceKey(event->original_network, event->transport_stream, event->service.value()));
        if (channel != listed.end()) {
            ordered.emplace_back(channel->second, event);
        }
    }
    std::ranges::stable_sort(ordered, [](const auto& left, const auto& right) {
        return std::tuple(left.first->number, left.second->starts) < std::tuple(right.first->number, right.second->starts);
    });
    for (const auto& [channel, event] : ordered) {
        document += programme(*event, std::to_string(channel->number));
    }
    document += "</tv>\n";
    return document;
}

} // namespace qvn::application
