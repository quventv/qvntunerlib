#include "host/guide_snapshot_codec.hpp"

#include <algorithm>
#include <cstdint>
#include <format>
#include <limits>
#include <stdexcept>
#include <utility>

#include <nlohmann/json.hpp>

#include "host/bounded_json.hpp"

namespace qvn::host {
namespace {

using Json = nlohmann::json;
using application::GuideEvent;

/// @brief The version of the snapshot.
constexpr unsigned version = 1;
/// @brief The depth of the events in the document: the document, its list of events, one event.
constexpr int event_depth = 2;
/// @brief The largest value of a field of four bits.
constexpr std::uint64_t largest_nibble = 15;
/// @brief The largest value of a field of one byte.
constexpr std::uint64_t largest_byte = 255;
/// @brief The largest value of a running status.
constexpr std::uint64_t largest_status = static_cast<std::uint64_t>(domain::RunningStatus::off_air);
/// @brief The largest value of a field of two bytes.
constexpr std::uint64_t largest_word = 65'535;

/// @brief Reads an unsigned number of a snapshot.
/// @param value The value.
/// @param largest The largest number allowed.
/// @return The number.
/// @exception std::invalid_argument The value is not an unsigned number or is above the largest.
[[nodiscard]] std::uint64_t unsigned_value(const Json& value, std::uint64_t largest)
{
    if (!value.is_number_unsigned() || value.get<std::uint64_t>() > largest) { throw std::invalid_argument("number outside snapshot range"); }
    return value.get<std::uint64_t>();
}

/// @brief Reads a signed number of a snapshot.
/// @param value The value.
/// @return The number.
/// @exception std::invalid_argument The value is not an integer that fits.
[[nodiscard]] std::int64_t signed_value(const Json& value)
{
    if (!value.is_number_integer()) { throw std::invalid_argument("number outside snapshot range"); }
    if (value.is_number_unsigned() && value.get<std::uint64_t>() > static_cast<std::uint64_t>((std::numeric_limits<std::int64_t>::max)())) {
        throw std::invalid_argument("number outside snapshot range");
    }
    return value.get<std::int64_t>();
}

/// @brief Reads a code of three letters from its stored text.
/// @tparam Code The type of the code.
/// @param value The stored string.
/// @return The code.
/// @exception std::invalid_argument The string is not a code of the type.
template <domain::LetterCodeType Code>
[[nodiscard]] Code stored_code(const Json& value)
{
    const auto code = Code::from(value.get<std::string>());
    if (!code) { throw std::invalid_argument("code outside snapshot range"); }
    return *code;
}

/// @brief Writes the details of an event.
/// @param details The details.
/// @return The document; the fields an earlier snapshot lacks are written only when set.
[[nodiscard]] Json write_details(const domain::EventDetails& details)
{
    Json content = Json::array();
    for (const auto& each : details.content) { content.push_back(Json::array({each.level1, each.level2, each.user})); }
    Json ratings = Json::array();
    for (const auto& each : details.ratings) { ratings.push_back({{"country", each.country.text()}, {"rating", each.rating}}); }
    Json components = Json::array();
    for (const auto& each : details.components) {
        components.push_back({{"streamContent", each.stream_content}, {"componentType", each.component_type}, {"tag", each.tag}, {"language", each.language.text()}});
    }
    Json written = {{"extendedDescription", details.extended_description}, {"content", std::move(content)}, {"ratings", std::move(ratings)},
        {"components", std::move(components)}};
    // An earlier snapshot holds none of these.
    if (!details.series_crid.empty()) { written["seriesCrid"] = details.series_crid; }
    if (!details.episode_crid.empty()) { written["episodeCrid"] = details.episode_crid; }
    if (details.running_status != domain::RunningStatus::undefined) { written["runningStatus"] = static_cast<std::uint8_t>(details.running_status); }
    return written;
}

/// @brief Reads a number of a snapshot that fits a byte.
/// @param value The value.
/// @param largest The largest number allowed.
/// @return The number.
/// @exception std::invalid_argument The value is out of range.
[[nodiscard]] std::uint8_t byte_of(const Json& value, std::uint64_t largest) { return static_cast<std::uint8_t>(unsigned_value(value, largest)); }

/// @brief Reads and writes the events of the guide as the JSON document of a snapshot, within the limits it is given.
class Document final {
public:
    /// @brief Makes a codec.
    /// @param limits What a snapshot may hold; they outlive the codec.
    explicit Document(const GuideSnapshotLimits& limits) noexcept : limits_(limits) {}

    /// @brief Reads the events of a snapshot, or says that its bytes are refused.
    /// @param contents The bytes of the file.
    /// @param log Takes the cause of a refusal.
    /// @param spent The same bytes when the caller gives them up, so that they are released before the events are built; or null.
    /// @return The events, or nothing when the bytes are malformed or outside the contract; any other failure propagates.
    [[nodiscard]] std::optional<std::vector<GuideEvent>> restored(const std::string& contents, SnapshotLog& log, std::string* spent) const
    {
        try {
            if (contents.size() > limits_.bytes) { throw std::invalid_argument("snapshot oversized"); }
            return read(contents, spent);
        } catch (const Json::exception&) {
            // Parser text quotes its input; only the kind is logged.
            log.note_cause("malformed JSON");
        } catch (const std::invalid_argument& refused) {
            log.note_cause(refused.what());
        }
        return std::nullopt;
    }

    /// @brief Writes the events of a snapshot.
    /// @param events The events.
    /// @param saved The instant of the saving.
    /// @return The text, which stops growing once it passes the limit of bytes, and the events it leaves out.
    /// @exception std::invalid_argument There are more events than the limits allow.
    [[nodiscard]] GuideSnapshotText write(std::span<const GuideEvent> events, std::chrono::sys_seconds saved) const
    {
        if (events.size() > limits_.events) { throw std::invalid_argument("too many events for snapshot"); }
        // Keys in dump order: events, savedAt, version.
        std::string text = R"({"events":[)";
        bool first = true;
        std::size_t kept = 0;
        for (const auto& event : events) {
            if (text.size() > limits_.bytes) { break; }
            ++kept;
            if (!first) { text += ','; }
            text += entry_of(event).dump(-1, ' ', false, Json::error_handler_t::replace);
            if (first) { text.reserve((std::min)(limits_.bytes, text.size() * events.size() + text.size() / 4)); }
            first = false;
        }
        text += std::format(R"(],"savedAt":{},"version":{}}})", saved.time_since_epoch().count(), version);
        return {std::move(text), events.size() - kept};
    }

private:
    /// @brief Writes one event.
    /// @param event The event.
    /// @return The entry.
    [[nodiscard]] static Json entry_of(const GuideEvent& event)
    {
        return {{"network", event.original_network}, {"transport", event.transport_stream}, {"service", event.service.value()}, {"event", event.event},
            {"starts", event.starts.time_since_epoch().count()}, {"lasts", event.lasts.count()}, {"title", event.title}, {"description", event.description},
            {"details", write_details(event.details)}};
    }

    /// @brief Reads a text of a snapshot.
    /// @param value The value.
    /// @return The text.
    /// @exception std::invalid_argument The text is too long or holds a null character.
    [[nodiscard]] std::string text_value(const Json& value) const
    {
        auto text = value.get<std::string>();
        if (text.size() > limits_.text || text.contains('\0')) { throw std::invalid_argument("text outside snapshot bound"); }
        return text;
    }

    /// @brief Refuses a value that is no list or holds too many entries.
    /// @param value The value.
    /// @exception std::invalid_argument The value is outside the bound.
    void require_bounded_array(const Json& value) const
    {
        if (!value.is_array() || value.size() > limits_.entries) { throw std::invalid_argument("list outside snapshot bound"); }
    }

    /// @brief Reads the genres of an event.
    /// @param list The list.
    /// @return The genres.
    /// @exception std::invalid_argument The list or a genre is out of range.
    [[nodiscard]] std::vector<domain::ContentNibble> read_genres(const Json& list) const
    {
        std::vector<domain::ContentNibble> genres;
        require_bounded_array(list);
        for (const auto& each : list) {
            if (!each.is_array() || each.size() != 3) { throw std::invalid_argument("genre outside snapshot range"); }
            genres.push_back({byte_of(each[0], largest_nibble), byte_of(each[1], largest_nibble), byte_of(each[2], largest_byte)});
        }
        return genres;
    }

    /// @brief Reads the ratings of an event.
    /// @param list The list.
    /// @return The ratings.
    /// @exception std::invalid_argument The list or a rating is out of range.
    [[nodiscard]] std::vector<domain::ParentalRating> read_ratings(const Json& list) const
    {
        std::vector<domain::ParentalRating> ratings;
        require_bounded_array(list);
        for (const auto& each : list) { ratings.push_back({stored_code<domain::CountryCode>(each.at("country")), byte_of(each.at("rating"), largest_byte)}); }
        return ratings;
    }

    /// @brief Reads the streams of an event.
    /// @param list The list.
    /// @return The streams.
    /// @exception std::invalid_argument The list or a stream is out of range.
    [[nodiscard]] std::vector<domain::EventComponent> read_components(const Json& list) const
    {
        std::vector<domain::EventComponent> components;
        require_bounded_array(list);
        for (const auto& each : list) {
            components.push_back({byte_of(each.at("streamContent"), largest_nibble), byte_of(each.at("componentType"), largest_byte),
                byte_of(each.at("tag"), largest_byte), stored_code<domain::LanguageCode>(each.at("language"))});
        }
        return components;
    }

    /// @brief Reads the details of an event.
    /// @param document The document.
    /// @return The details.
    /// @exception std::invalid_argument A field is out of range or the document is no object.
    [[nodiscard]] domain::EventDetails read_details(const Json& document) const
    {
        if (!document.is_object()) { throw std::invalid_argument("details outside snapshot range"); }
        domain::EventDetails details;
        details.extended_description = text_value(document.at("extendedDescription"));
        details.content = read_genres(document.at("content"));
        details.ratings = read_ratings(document.at("ratings"));
        details.components = read_components(document.at("components"));
        if (document.contains("seriesCrid")) { details.series_crid = text_value(document.at("seriesCrid")); }
        if (document.contains("episodeCrid")) { details.episode_crid = text_value(document.at("episodeCrid")); }
        if (document.contains("runningStatus")) {
            const auto status = byte_of(document.at("runningStatus"), largest_status);
            details.running_status = static_cast<domain::RunningStatus>(status);
        }
        return details;
    }

    /// @brief Reads one event.
    /// @param entry The entry.
    /// @return The event.
    /// @exception std::invalid_argument A field is out of range.
    [[nodiscard]] GuideEvent read_event(const Json& entry) const
    {
        const auto lasts = signed_value(entry.at("lasts"));
        if (lasts <= 0) { throw std::invalid_argument("event length outside snapshot range"); }
        GuideEvent event{static_cast<std::uint16_t>(unsigned_value(entry.at("network"), largest_word)), static_cast<std::uint16_t>(unsigned_value(entry.at("transport"), largest_word)),
            domain::ServiceId(static_cast<std::uint16_t>(unsigned_value(entry.at("service"), largest_word))), static_cast<std::uint16_t>(unsigned_value(entry.at("event"), largest_word)),
            std::chrono::sys_seconds(std::chrono::seconds(signed_value(entry.at("starts")))), std::chrono::seconds(lasts), text_value(entry.at("title")),
            text_value(entry.at("description"))};
        event.details = read_details(entry.at("details"));
        return event;
    }

    /// @brief Reads the events of a document.
    /// @param contents The text.
    /// @param spent The same text when the caller gives it up, or null.
    /// @return The events.
    /// @exception std::invalid_argument The document is outside the contract.
    /// @exception nlohmann::json::exception The text is not JSON.
    [[nodiscard]] std::vector<GuideEvent> read(const std::string& contents, std::string* spent) const
    {
        std::vector<GuideEvent> events;
        const auto document = BoundedJson().parse(contents, 8, event_depth, [&](const std::string& container, Json& entry) {
            if (container != "events") { throw std::invalid_argument("snapshot event outside the list of events"); }
            if (events.size() >= limits_.events) { throw std::invalid_argument("snapshot event count outside bound"); }
            events.push_back(read_event(entry));
        });
        if (spent != nullptr) { *spent = std::string(); }
        if (unsigned_value(document.at("version"), std::numeric_limits<unsigned>::max()) != version) { throw std::invalid_argument("snapshot version unsupported"); }
        static_cast<void>(signed_value(document.at("savedAt")));
        const auto& entries = document.at("events");
        if (!entries.is_array() || !entries.empty()) { throw std::invalid_argument("snapshot events outside snapshot range"); }
        return events;
    }

    /// @brief What a snapshot may hold.
    const GuideSnapshotLimits& limits_;
};

} // namespace

std::optional<std::vector<application::GuideEvent>> GuideSnapshotCodec::restored(const std::string& contents, SnapshotLog& log) const
{
    return Document(limits_).restored(contents, log, nullptr);
}

std::optional<std::vector<application::GuideEvent>> GuideSnapshotCodec::restored(std::string&& contents, SnapshotLog& log) const
{
    std::string owned = std::move(contents);
    return Document(limits_).restored(owned, log, &owned);
}

std::string GuideSnapshotCodec::written(std::span<const application::GuideEvent> events, std::chrono::sys_seconds saved) const
{
    return counted(events, saved).text;
}

GuideSnapshotText GuideSnapshotCodec::counted(std::span<const application::GuideEvent> events, std::chrono::sys_seconds saved) const
{
    return Document(limits_).write(events, saved);
}

} // namespace qvn::host