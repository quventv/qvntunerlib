#include "host/file_guide_persistence.hpp"

#include <algorithm>
#include <chrono>
#include <format>
#include <limits>
#include <optional>
#include <stdexcept>
#include <utility>

#include <nlohmann/json.hpp>
#include <spdlog/spdlog.h>

#include "host/bounded_json.hpp"
#include "host/snapshot_files.hpp"

namespace qvn::host {
namespace {

using Json = nlohmann::json;
using application::GuideEvent;

constexpr unsigned version = 1;
constexpr std::uint64_t largest_nibble = 15;
constexpr std::uint64_t largest_byte = 255;
constexpr std::uint64_t largest_word = 65'535;

[[nodiscard]] std::uint64_t unsigned_value(const Json& value, std::uint64_t largest)
{
    if (!value.is_number_unsigned() || value.get<std::uint64_t>() > largest) { throw std::invalid_argument("number outside snapshot range"); }
    return value.get<std::uint64_t>();
}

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
    return {{"extendedDescription", details.extended_description}, {"content", std::move(content)}, {"ratings", std::move(ratings)},
        {"components", std::move(components)}};
}

[[nodiscard]] std::uint8_t byte_of(const Json& value, std::uint64_t largest) { return static_cast<std::uint8_t>(unsigned_value(value, largest)); }

/// @brief Reads and writes the events of the guide as the JSON document of a snapshot, within the limits it is given.
class SnapshotCodec final {
public:
    /// @brief Makes a codec.
    /// @param limits What a snapshot may hold; they outlive the codec.
    explicit SnapshotCodec(const GuideSnapshotLimits& limits) noexcept : limits_(limits) {}

    /// @brief Reads the events of a snapshot, or says that its bytes are refused.
    /// @param contents The bytes of the file.
    /// @param log Takes the cause of a refusal.
    /// @return The events, or nothing when the bytes are malformed or outside the contract; any other failure propagates.
    [[nodiscard]] std::optional<std::vector<GuideEvent>> restored(const std::string& contents, SnapshotLog& log) const
    {
        try {
            if (contents.size() > limits_.bytes) { throw std::invalid_argument("snapshot oversized"); }
            return read(BoundedJson().parse(contents));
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
    /// @return The document.
    /// @exception std::invalid_argument There are more events than the limits allow.
    [[nodiscard]] Json write(std::span<const GuideEvent> events, std::chrono::sys_seconds saved) const
    {
        if (events.size() > limits_.events) { throw std::invalid_argument("too many events for snapshot"); }
        Json entries = Json::array();
        for (const auto& event : events) {
            entries.push_back({{"network", event.original_network}, {"transport", event.transport_stream}, {"service", event.service.value()}, {"event", event.event},
                {"starts", event.starts.time_since_epoch().count()}, {"lasts", event.lasts.count()}, {"title", event.title}, {"description", event.description},
                {"details", write_details(event.details)}});
        }
        return {{"version", version}, {"savedAt", saved.time_since_epoch().count()}, {"events", std::move(entries)}};
    }

private:
    [[nodiscard]] std::string text_value(const Json& value) const
    {
        auto text = value.get<std::string>();
        if (text.size() > limits_.text || text.contains('\0')) { throw std::invalid_argument("text outside snapshot bound"); }
        return text;
    }

    void require_bounded_array(const Json& value) const
    {
        if (!value.is_array() || value.size() > limits_.entries) { throw std::invalid_argument("list outside snapshot bound"); }
    }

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

    [[nodiscard]] std::vector<domain::ParentalRating> read_ratings(const Json& list) const
    {
        std::vector<domain::ParentalRating> ratings;
        require_bounded_array(list);
        for (const auto& each : list) { ratings.push_back({stored_code<domain::CountryCode>(each.at("country")), byte_of(each.at("rating"), largest_byte)}); }
        return ratings;
    }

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

    [[nodiscard]] domain::EventDetails read_details(const Json& document) const
    {
        if (!document.is_object()) { throw std::invalid_argument("details outside snapshot range"); }
        domain::EventDetails details;
        details.extended_description = text_value(document.at("extendedDescription"));
        details.content = read_genres(document.at("content"));
        details.ratings = read_ratings(document.at("ratings"));
        details.components = read_components(document.at("components"));
        return details;
    }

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

    [[nodiscard]] std::vector<GuideEvent> read(const Json& document) const
    {
        if (unsigned_value(document.at("version"), std::numeric_limits<unsigned>::max()) != version) { throw std::invalid_argument("snapshot version unsupported"); }
        static_cast<void>(signed_value(document.at("savedAt")));
        const auto& entries = document.at("events");
        if (!entries.is_array() || entries.size() > limits_.events) { throw std::invalid_argument("snapshot event count outside bound"); }
        std::vector<GuideEvent> events;
        events.reserve(entries.size());
        for (const auto& entry : entries) { events.push_back(read_event(entry)); }
        return events;
    }

    const GuideSnapshotLimits& limits_;
};
} // namespace

FileGuidePersistence::FileGuidePersistence(const std::filesystem::path& directory, std::shared_ptr<spdlog::logger> logger, SnapshotWriter writer,
    GuideSnapshotLimits limits)
    : path_(directory / "guide.json"), log_(std::move(logger), "Guide"), writer_(std::move(writer)), limits_(limits)
{
    SnapshotFiles().clear_leftovers(path_, log_);
}

std::vector<GuideEvent> FileGuidePersistence::load() noexcept
{
    try {
        const std::scoped_lock lock(mutex_);
        const auto read = SnapshotFiles().read(path_, limits_.bytes);
        if (!read) { log_.warn_once(code_of(read.error())); return {}; }
        if (!*read) {
            log_.debug("no snapshot was found");
            return {};
        }
        if (auto events = SnapshotCodec(limits_).restored(**read, log_)) {
            log_.info(std::format("{} events were read", events->size()));
            return std::move(*events);
        }
        log_.warn_once(SnapshotFiles().set_aside(path_) ? "is malformed or unsupported; kept aside" : "is malformed or unsupported; could not keep it aside");
    } catch (...) {
        // An operational failure does not make the stored contents malformed.
        log_.note_handled();
        log_.warn_once("could not be read; kept in place");
    }
    return {};
}

std::expected<void, application::GuideSaveFailure> FileGuidePersistence::save(std::span<const GuideEvent> events, std::chrono::sys_seconds saved) noexcept
{
    try {
        const std::scoped_lock lock(mutex_);
        if (events.size() > limits_.events) { return std::unexpected(application::GuideSaveFailure::too_large); }
        const auto contents = SnapshotCodec(limits_).write(events, saved).dump(-1, ' ', false, Json::error_handler_t::replace);
        if (contents.size() > limits_.bytes) { return std::unexpected(application::GuideSaveFailure::too_large); }
        const auto stored = writer_ ? writer_(path_, contents) : AtomicSnapshotFile(path_).replace(contents);
        if (!stored) {
            log_.warn_once(stored.error().replaced ? "was replaced, but could not be flushed" : "could not be written");
            return std::unexpected(stored.error().replaced ? application::GuideSaveFailure::not_flushed : application::GuideSaveFailure::not_written);
        }
        log_.debug(std::format("{} events were written", events.size()));
        return {};
    } catch (...) {
        log_.note_handled();
        return std::unexpected(application::GuideSaveFailure::not_prepared);
    }
}

} // namespace qvn::host
