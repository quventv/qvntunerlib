#include "adapters/tsduck/event_descriptor_reader.hpp"

#include <algorithm>
#include <array>
#include <utility>

#include "adapters/tsduck/dvb_language.hpp"

namespace qvn::adapters {

namespace {

constexpr std::uint8_t component_tag = 0x50;
constexpr std::uint8_t short_event_tag = 0x4D;
constexpr std::uint8_t extended_event_tag = 0x4E;
constexpr std::uint8_t content_tag = 0x54;
constexpr std::uint8_t parental_rating_tag = 0x55;
constexpr std::size_t rating_entry = 4;
constexpr std::size_t component_minimum = 6;
constexpr std::size_t short_event_minimum = 5;
constexpr std::size_t extended_event_minimum = 6;

/// @brief Reads the first whole short event descriptor.
class ShortEventHandler final : public EventDescriptorHandler {
public:
    [[nodiscard]] std::uint8_t tag() const noexcept override { return short_event_tag; }

    void read(std::span<const std::uint8_t> body, const TextDecoder& decode, EventFacts& facts) const override
    {
        if (facts.short_event || body.size() < short_event_minimum) { return; }
        const std::size_t title = body[3];
        if (4 + title + 1 > body.size()) { return; }
        const std::size_t text = body[4 + title];
        if (4 + title + 1 + text > body.size()) { return; }
        facts.short_event = EventFacts::ShortEvent{DvbLanguage().lower(body), decode(body.subspan(4, title)), decode(body.subspan(5 + title, text))};
    }
};

/// @brief Reads one piece of the long description.
class ExtendedEventHandler final : public EventDescriptorHandler {
public:
    [[nodiscard]] std::uint8_t tag() const noexcept override { return extended_event_tag; }

    void read(std::span<const std::uint8_t> body, const TextDecoder& decode, EventFacts& facts) const override
    {
        if (body.size() < extended_event_minimum) { return; }
        const std::size_t items = body[4];
        if (5 + items + 1 > body.size()) { return; }
        const std::size_t text = body[5 + items];
        if (5 + items + 1 + text > body.size()) { return; }
        facts.extended.push_back({static_cast<std::uint8_t>(body[0] >> 4), DvbLanguage().lower(body.subspan(1)), decode(body.subspan(6 + items, text))});
    }
};

/// @brief Reads the genres of the content descriptor.
class ContentHandler final : public EventDescriptorHandler {
public:
    [[nodiscard]] std::uint8_t tag() const noexcept override { return content_tag; }

    void read(std::span<const std::uint8_t> body, const TextDecoder&, EventFacts& facts) const override
    {
        for (; body.size() >= 2; body = body.subspan(2)) {
            facts.content.push_back({static_cast<std::uint8_t>(body[0] >> 4), static_cast<std::uint8_t>(body[0] & 0x0F), body[1]});
        }
    }
};

/// @brief Reads the ratings of the parental rating descriptor.
class ParentalRatingHandler final : public EventDescriptorHandler {
public:
    [[nodiscard]] std::uint8_t tag() const noexcept override { return parental_rating_tag; }

    void read(std::span<const std::uint8_t> body, const TextDecoder&, EventFacts& facts) const override
    {
        for (; body.size() >= rating_entry; body = body.subspan(rating_entry)) {
            auto country = DvbLanguage().upper(body);
            if (!country.empty()) { facts.ratings.push_back({std::move(country), body[3]}); }
        }
    }
};

/// @brief Reads the streams of the component descriptor.
class ComponentHandler final : public EventDescriptorHandler {
public:
    [[nodiscard]] std::uint8_t tag() const noexcept override { return component_tag; }

    void read(std::span<const std::uint8_t> body, const TextDecoder&, EventFacts& facts) const override
    {
        if (body.size() < component_minimum) { return; }
        facts.components.push_back({static_cast<std::uint8_t>(body[0] & 0x0F), body[1], body[2], DvbLanguage().lower(body.subspan(3))});
    }
};

/// @brief Joins the pieces of the long description that follow one another from the first.
/// @param pieces The pieces in any order.
/// @param language The language to join.
/// @return The text of the pieces numbered 0, 1, 2 and so on up to the first number missing.
std::string joined(const std::vector<EventFacts::ExtendedPiece>& pieces, const std::string& language)
{
    std::vector<const EventFacts::ExtendedPiece*> chosen;
    for (const auto& piece : pieces) {
        if (piece.language == language) { chosen.push_back(&piece); }
    }
    std::ranges::stable_sort(chosen, {}, [](const EventFacts::ExtendedPiece* piece) { return piece->number; });
    std::string text;
    std::uint8_t expected = 0;
    for (const auto* piece : chosen) {
        if (piece->number < expected) { continue; }
        if (piece->number != expected) { break; }
        text += piece->text;
        ++expected;
    }
    return text;
}

} // namespace

class EventDescriptorReader::Table final {
public:
    Table() = default;
    Table(const Table&) = delete;
    Table& operator=(const Table&) = delete;

    [[nodiscard]] const EventDescriptorHandler* find(std::uint8_t tag) const noexcept
    {
        const auto found = std::ranges::find(handlers_, tag, [](const EventDescriptorHandler* each) { return each->tag(); });
        return found == handlers_.end() ? nullptr : *found;
    }

    [[nodiscard]] std::vector<std::uint8_t> tags() const
    {
        std::vector<std::uint8_t> listed;
        for (const auto* handler : handlers_) { listed.push_back(handler->tag()); }
        return listed;
    }

private:
    ShortEventHandler short_event_;
    ExtendedEventHandler extended_event_;
    ContentHandler content_;
    ParentalRatingHandler rating_;
    ComponentHandler component_;
    std::array<const EventDescriptorHandler*, 5> handlers_{&short_event_, &extended_event_, &content_, &rating_, &component_};
};

EventDescriptorReader::EventDescriptorReader(TextDecoder decode) : decode_(std::move(decode)), table_(std::make_unique<Table>()) {}

EventDescriptorReader::~EventDescriptorReader() = default;

EventReading EventDescriptorReader::read(std::span<const DescriptorView> descriptors) const
{
    EventFacts facts;
    for (const auto& descriptor : descriptors) {
        if (const auto* handler = table_->find(descriptor.tag)) { handler->read(descriptor.body, decode_, facts); }
    }

    EventReading reading;
    std::string language;
    if (facts.short_event) {
        reading.title = std::move(facts.short_event->title);
        reading.description = std::move(facts.short_event->description);
        language = facts.short_event->language;
    }
    if (!facts.extended.empty()) {
        const bool spoken = std::ranges::any_of(facts.extended, [&](const auto& piece) { return piece.language == language; });
        reading.details.extended_description = joined(facts.extended, spoken ? language : facts.extended.front().language);
    }
    reading.details.content = std::move(facts.content);
    reading.details.ratings = std::move(facts.ratings);
    reading.details.components = std::move(facts.components);
    return reading;
}

std::vector<std::uint8_t> EventDescriptorReader::handled_tags() const
{
    return table_->tags();
}

} // namespace qvn::adapters
