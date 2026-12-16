#include "application/guide_assembler.hpp"
#include "application/service_identity_text.hpp"
#include "application/utf8_scalar.hpp"
#include "application/xml_text.hpp"
#include "domain/event_vocabulary.hpp"

#include <algorithm>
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
    return ServiceIdentityText::to_text(event.identity());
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

/// @brief Joins the short and the extended description of an event into one text.
class JoinedDescription final {
public:
    /// @brief Initializes the join of the descriptions of an event.
    /// @param event The event, which outlives this object.
    explicit JoinedDescription(const GuideEvent& event) noexcept : brief_(event.description), extended_(event.details.extended_description) {}

    /// @brief Gets the joined text.
    /// @return One description when the other adds nothing; otherwise both, on two lines unless one sentence spans them.
    [[nodiscard]] std::string text() const
    {
        if (extended_.empty()) { return std::string(brief_); }
        if (extended_.starts_with(brief_)) { return std::string(extended_); }
        std::string joined(brief_);
        if (!spans()) { joined += '\n'; }
        joined += extended_;
        return joined;
    }

private:
    // A shorter text did not fill its descriptor.
    static constexpr std::size_t shortest_cut = 64;

    [[nodiscard]] bool spans() const noexcept
    {
        if (brief_.ends_with(' ') || std::string_view(" ,;:)").contains(extended_.front())) { return true; }
        return brief_.size() >= shortest_cut && (splits_word() || splits_number());
    }

    [[nodiscard]] bool splits_word() const noexcept
    {
        if (brief_.ends_with('\'') || brief_.ends_with("\xE2\x80\x99")) { return true; }
        if (std::string_view(".!?\n").contains(brief_.back()) || brief_.ends_with("\xE2\x80\xA6")) { return false; }
        const std::uint32_t first = Utf8Scalar(extended_).value;
        return (first >= 'a' && first <= 'z') || (first >= 0xDF && first <= 0xFF && first != 0xF7);
    }

    [[nodiscard]] bool splits_number() const noexcept
    {
        return is_digit(brief_.back()) && is_digit(extended_.front());
    }

    [[nodiscard]] static constexpr bool is_digit(char unit) noexcept { return unit >= '0' && unit <= '9'; }

    std::string_view brief_;
    std::string_view extended_;
};

std::string programme(const GuideEvent& event, std::string_view channel)
{
    std::string written = std::format("  <programme start=\"{}\" stop=\"{}\" channel=\"{}\">\n    <title>{}</title>\n",
        instant(event.starts), instant(event.starts + event.lasts), channel, XmlText().escaped(event.title));
    const std::string described = JoinedDescription(event).text();
    if (!described.empty()) {
        written += std::format("    <desc>{}</desc>\n", XmlText().escaped(described));
    }
    const domain::EventVocabulary words;
    for (const auto genre : words.genres_of(event.details.content)) {
        written += std::format("    <category>{}</category>\n", XmlText().escaped(genre));
    }
    if (!event.details.episode_crid.empty()) {
        written += std::format("    <episode-num system=\"crid\">{}</episode-num>\n", XmlText().escaped(event.details.episode_crid));
    }
    if (!event.details.series_crid.empty()) {
        written += std::format("    <episode-num system=\"crid-series\">{}</episode-num>\n", XmlText().escaped(event.details.series_crid));
    }
    for (const auto& [country, age] : words.ages_of(event.details.ratings)) {
        written += std::format("    <rating system=\"DVB-{}\">\n      <value>{}+</value>\n    </rating>\n", XmlText().escaped(country), age);
    }
    written += "  </programme>\n";
    return written;
}

constexpr std::string_view opening = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<tv generator-info-name=\"qvntuner\">\n";

/// @brief Validates the calendar range of every positive event.
/// @param events The events to validate.
/// @return Nothing when valid, or the refusal.
using ServiceKey = std::tuple<std::uint16_t, std::uint16_t, std::uint16_t>;
using ListedChannels = std::map<ServiceKey, const GuideChannel*>;

/// Writes the element of each listed service once, in order, and gives back the services it wrote.
ListedChannels write_channels(std::span<const GuideChannel> channels, std::string& document)
{
    ListedChannels listed;
    for (const GuideChannel& channel : channels) {
        if (listed.try_emplace(ServiceKey(channel.original_network, channel.transport_stream, channel.service.value()), &channel).second) {
            document += std::format("  <channel id=\"{}\">\n    <display-name>{}</display-name>\n  </channel>\n", channel.number,
                XmlText().escaped(channel.name));
        }
    }
    return listed;
}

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

std::string GuideAssembler::channels_only(std::span<const GuideChannel> channels) const
{
    std::string document(opening);
    static_cast<void>(write_channels(channels, document));
    document += "</tv>\n";
    return document;
}

std::expected<std::string, GuideAssemblyError> GuideAssembler::assemble(std::span<const GuideEvent> events, std::span<const GuideChannel> channels) const
{
    if (const auto checked = validate(events); !checked) { return std::unexpected(checked.error()); }
    std::string document(opening);
    const auto listed = write_channels(channels, document);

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
