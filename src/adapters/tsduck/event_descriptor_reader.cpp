#include "adapters/tsduck/event_descriptor_reader.hpp"

#include <algorithm>
#include <array>
#include <optional>
#include <string_view>
#include <utility>

#include "adapters/tsduck/dvb_language.hpp"

namespace qvn::adapters {

namespace {

/// @brief The tags of the descriptors an event is read from, in ETSI EN 300 468.
constexpr std::uint8_t component_tag = 0x50;
constexpr std::uint8_t short_event_tag = 0x4D;
constexpr std::uint8_t extended_event_tag = 0x4E;
constexpr std::uint8_t content_tag = 0x54;
constexpr std::uint8_t parental_rating_tag = 0x55;
constexpr std::uint8_t content_identifier_tag = 0x76;
/// @brief The types of CRID of ETSI TS 102 323 the guide keeps, and where a content identifier entry holds its CRID.
constexpr std::uint8_t crid_type_programme = 0x01;
constexpr std::uint8_t crid_type_series = 0x02;
constexpr std::uint8_t crid_location_inline = 0;
constexpr std::uint8_t crid_location_reference = 1;
constexpr std::size_t crid_reference_entry = 3;
/// @brief The bytes of an entry of a parental rating descriptor, and the least bytes of the descriptors with a fixed head.
constexpr std::size_t rating_entry = 4;
constexpr std::size_t component_minimum = 6;
constexpr std::size_t short_event_minimum = 5;
constexpr std::size_t extended_event_minimum = 6;

/// @brief Reads a length byte, when the body reaches it.
/// @param body The bytes of the descriptor.
/// @param at The position of the byte.
/// @return The length, or nothing when the body ends before it.
std::optional<std::size_t> length_at(std::span<const std::uint8_t> body, std::size_t at)
{
    if (at >= body.size()) { return std::nullopt; }
    return body[at];
}

/// @brief Counts and writes an entry or a descriptor that a handler left out.
/// @param context What the reader writes through.
/// @param facts The facts that count it.
/// @param what Names the kind of descriptor.
/// @param size The bytes of the entry or the descriptor.
void left_out(const EventContext& context, EventFacts& facts, std::string_view what, std::size_t size)
{
    ++facts.skipped;
    context.diagnostics.trace("event.descriptor", "An entry of a {} descriptor of {} bytes was left out.", what, size);
}

/// @brief Counts and writes the bytes that ended a descriptor inside an entry.
/// @param context What the reader writes through.
/// @param facts The facts that count it.
/// @param what Names the kind of descriptor.
/// @param size The bytes left.
void cut_short(const EventContext& context, EventFacts& facts, std::string_view what, std::size_t size)
{
    ++facts.truncated;
    context.diagnostics.trace("event.descriptor", "A {} descriptor ended inside an entry, {} bytes short of one.", what, size);
}

/// @brief Reads the first whole short event descriptor.
class ShortEventHandler final : public EventDescriptorHandler {
public:
    /// @inheritdoc
    [[nodiscard]] std::uint8_t tag() const noexcept override { return short_event_tag; }

    /// @inheritdoc
    void read(std::span<const std::uint8_t> body, const EventContext& context, EventFacts& facts) const override
    {
        if (facts.short_event) { return; }
        const auto title = length_at(body, 3);
        const auto text = title ? length_at(body, 4 + *title) : std::nullopt;
        if (body.size() < short_event_minimum || !text || 5 + *title + *text > body.size()) {
            left_out(context, facts, "short event", body.size());
            return;
        }
        facts.short_event = EventFacts::ShortEvent{DvbLanguage().lower(body), context.decode(body.subspan(4, *title)), context.decode(body.subspan(5 + *title, *text))};
    }
};

/// @brief Reads one piece of the long description.
class ExtendedEventHandler final : public EventDescriptorHandler {
public:
    /// @inheritdoc
    [[nodiscard]] std::uint8_t tag() const noexcept override { return extended_event_tag; }

    /// @inheritdoc
    void read(std::span<const std::uint8_t> body, const EventContext& context, EventFacts& facts) const override
    {
        const auto items = length_at(body, 4);
        const auto text = items ? length_at(body, 5 + *items) : std::nullopt;
        if (body.size() < extended_event_minimum || !text || 6 + *items + *text > body.size()) {
            left_out(context, facts, "extended event", body.size());
            return;
        }
        facts.extended.push_back({static_cast<std::uint8_t>(body[0] >> 4), DvbLanguage().lower(body.subspan(1)), context.decode(body.subspan(6 + *items, *text))});
    }
};

/// @brief Reads the genres of the content descriptor.
class ContentHandler final : public EventDescriptorHandler {
public:
    /// @inheritdoc
    [[nodiscard]] std::uint8_t tag() const noexcept override { return content_tag; }

    /// @inheritdoc
    void read(std::span<const std::uint8_t> body, const EventContext& context, EventFacts& facts) const override
    {
        for (; body.size() >= 2; body = body.subspan(2)) {
            facts.content.push_back({static_cast<std::uint8_t>(body[0] >> 4), static_cast<std::uint8_t>(body[0] & 0x0F), body[1]});
        }
        if (!body.empty()) { cut_short(context, facts, "content", body.size()); }
    }
};

/// @brief Reads the ratings of the parental rating descriptor.
class ParentalRatingHandler final : public EventDescriptorHandler {
public:
    /// @inheritdoc
    [[nodiscard]] std::uint8_t tag() const noexcept override { return parental_rating_tag; }

    /// @inheritdoc
    void read(std::span<const std::uint8_t> body, const EventContext& context, EventFacts& facts) const override
    {
        for (; body.size() >= rating_entry; body = body.subspan(rating_entry)) {
            if (const auto country = DvbLanguage().upper(body)) { facts.ratings.push_back({*country, body[3]}); }
            else { left_out(context, facts, "parental rating", rating_entry); }
        }
        if (!body.empty()) { cut_short(context, facts, "parental rating", body.size()); }
    }
};

/// @brief Reads the streams of the component descriptor.
class ComponentHandler final : public EventDescriptorHandler {
public:
    /// @inheritdoc
    [[nodiscard]] std::uint8_t tag() const noexcept override { return component_tag; }

    /// @inheritdoc
    void read(std::span<const std::uint8_t> body, const EventContext& context, EventFacts& facts) const override
    {
        if (body.size() < component_minimum) {
            left_out(context, facts, "component", body.size());
            return;
        }
        facts.components.push_back({static_cast<std::uint8_t>(body[0] & 0x0F), body[1], body[2], DvbLanguage().lower(body.subspan(3))});
    }
};

/// @brief Reads the CRIDs of the content identifier descriptor that sit in the descriptor.
/// @details Types 0x01 (programme) and 0x02 (series) of ETSI TS 102 323 are kept, the first of each; another type is no concern of the guide.
/// A CRID given by reference to a table of content identifiers is left out.
class ContentIdentifierHandler final : public EventDescriptorHandler {
public:
    /// @inheritdoc
    [[nodiscard]] std::uint8_t tag() const noexcept override { return content_identifier_tag; }

    /// @inheritdoc
    void read(std::span<const std::uint8_t> body, const EventContext& context, EventFacts& facts) const override
    {
        while (!body.empty()) {
            const std::uint8_t type = body[0] >> 2;
            const std::uint8_t location = body[0] & 0x03;
            if (location == crid_location_inline) {
                const auto length = length_at(body, 1);
                if (!length || 2 + *length > body.size()) {
                    cut_short(context, facts, "content identifier", body.size());
                    context.diagnostics.warning("event.crid_truncated", "A content identifier descriptor ended inside an entry; the entries before it were kept.");
                    return;
                }
                keep(body.subspan(2, *length), type, facts, context);
                body = body.subspan(2 + *length);
            } else if (location == crid_location_reference && body.size() >= crid_reference_entry) {
                left_out(context, facts, "content identifier", crid_reference_entry);
                body = body.subspan(crid_reference_entry);
            } else if (location == crid_location_reference) {
                cut_short(context, facts, "content identifier", body.size());
                context.diagnostics.warning("event.crid_truncated", "A content identifier descriptor ended inside an entry; the entries before it were kept.");
                return;
            } else {
                // A reserved location gives no length to skip by.
                left_out(context, facts, "content identifier", body.size());
                context.diagnostics.warning("event.crid_reserved", "A content identifier descriptor held an entry of a reserved location; it and what follows were left out.");
                return;
            }
        }
    }

private:
    /// @brief Keeps a CRID as the first of its kind.
    /// @param text The bytes of the CRID, `authority/identifier`.
    /// @param type The type of the CRID.
    /// @param facts The facts that keep it.
    /// @param context What the reader writes through.
    static void keep(std::span<const std::uint8_t> text, std::uint8_t type, EventFacts& facts, const EventContext& context)
    {
        std::string* target = type == crid_type_series ? &facts.series_crid : type == crid_type_programme ? &facts.episode_crid : nullptr;
        if (target == nullptr || !target->empty() || text.empty()) { return; }
        target->assign("crid://");
        target->append(text.begin(), text.end());
        context.diagnostics.debug("event.crid", "A CRID of {} bytes was read for a {}.", text.size(), type == crid_type_series ? "series" : "programme");
    }
};

/// @brief Joins the pieces of the long description that follow one another from the first, taking their text.
/// @details The text of the first piece is moved into the result, so the pieces of that language are left with their text
/// emptied or moved from and must not be read again; the caller owns them and reads no more than their language afterwards.
/// @param pieces The pieces in any order.
/// @param language The language to join.
/// @return The text of the pieces numbered 0, 1, 2 and so on up to the first number missing.
std::string take_joined(std::vector<EventFacts::ExtendedPiece>& pieces, const domain::LanguageCode& language)
{
    std::vector<EventFacts::ExtendedPiece*> chosen;
    std::size_t total = 0;
    for (auto& piece : pieces) {
        if (piece.language == language) {
            chosen.push_back(&piece);
            total += piece.text.size();
        }
    }
    std::ranges::stable_sort(chosen, {}, [](const EventFacts::ExtendedPiece* piece) { return piece->number; });
    std::string text;
    std::uint8_t expected = 0;
    for (auto* piece : chosen) {
        if (piece->number < expected) { continue; }
        if (piece->number != expected) { break; }
        if (expected == 0) {
            text = std::move(piece->text);
            if (chosen.size() > 1) { text.reserve(total); }
        } else {
            text += piece->text;
        }
        ++expected;
    }
    return text;
}

/// @brief Makes the reading of an event from what its descriptors said.
/// @param facts The facts, which are moved from.
/// @return The title, the descriptions and the details; the long description joins the pieces of the short event's language
/// when there are some, of the first piece's otherwise.
EventReading composed(EventFacts facts)
{
    EventReading reading;
    domain::LanguageCode language;
    if (facts.short_event) {
        reading.title = std::move(facts.short_event->title);
        reading.description = std::move(facts.short_event->description);
        language = facts.short_event->language;
    }
    if (!facts.extended.empty()) {
        const bool spoken = std::ranges::any_of(facts.extended, [&](const auto& piece) { return piece.language == language; });
        reading.details.extended_description = take_joined(facts.extended, spoken ? language : facts.extended.front().language);
    }
    reading.details.content = std::move(facts.content);
    reading.details.ratings = std::move(facts.ratings);
    reading.details.components = std::move(facts.components);
    reading.details.series_crid = std::move(facts.series_crid);
    reading.details.episode_crid = std::move(facts.episode_crid);
    reading.skipped = facts.skipped;
    reading.truncated = facts.truncated;
    return reading;
}

} // namespace

class EventDescriptorReader::Table final {
public:
    Table() = default;
    Table(const Table&) = delete;
    Table& operator=(const Table&) = delete;

    /// @brief Gets the handlers by tag.
    /// @return The table.
    [[nodiscard]] const DescriptorTable<EventDescriptorHandler>& handlers() const noexcept { return table_; }

private:
    ShortEventHandler short_event_;
    ExtendedEventHandler extended_event_;
    ContentHandler content_;
    ParentalRatingHandler rating_;
    ComponentHandler component_;
    ContentIdentifierHandler identifier_;
    DescriptorTable<EventDescriptorHandler> table_{std::vector<const EventDescriptorHandler*>{
        &short_event_, &extended_event_, &content_, &rating_, &component_, &identifier_}};
};

EventDescriptorReader::EventDescriptorReader(TextDecoder decode) : diagnostics_(quiet_), decode_(std::move(decode)), table_(std::make_unique<Table>()) {}

EventDescriptorReader::EventDescriptorReader(TextDecoder decode, application::Diagnostics& diagnostics)
    : diagnostics_(diagnostics), decode_(std::move(decode)), table_(std::make_unique<Table>()) {}

EventDescriptorReader::~EventDescriptorReader() = default;

EventReading EventDescriptorReader::read(std::span<const DescriptorView> descriptors) const
{
    EventFacts facts;
    const EventContext context{decode_, diagnostics_};
    for (const auto& descriptor : descriptors) {
        if (const auto* handler = table_->handlers().find(descriptor.tag)) { handler->read(descriptor.body, context, facts); }
    }
    return composed(std::move(facts));
}

std::vector<std::uint8_t> EventDescriptorReader::handled_tags() const
{
    return table_->handlers().tags();
}

} // namespace qvn::adapters
