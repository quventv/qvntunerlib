#include "host/file_lineup_persistence.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <fstream>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <tuple>
#include <utility>

#include <nlohmann/json.hpp>
#include <spdlog/spdlog.h>

#include "application/carrier_grammar.hpp"
#include "application/handled_exception.hpp"
#include "application/multiplex_key.hpp"
#include "domain/service_vocabulary.hpp"
#include "host/atomic_snapshot_file.hpp"

namespace qvn::host {
namespace {

using Json = nlohmann::json;
using Channel = application::Channel;
constexpr std::size_t maximum_bytes = 16 * 1024 * 1024;
constexpr std::size_t maximum_channels = 10000;
constexpr std::size_t maximum_name = 4096;
constexpr std::size_t maximum_components = 4096;
constexpr unsigned legacy_version = 1;
constexpr unsigned numbered_version = 2;
constexpr unsigned version = 3;

/// @brief Writes all tuning fields through the multiplex hierarchy's pure visitor.
class CarrierDocument final : public domain::MultiplexVisitor<Json> {
public:
    /// @inheritdoc
    Json visit(const domain::TerrestrialMultiplex& carrier) override
    {
        const auto pipe = carrier.plp();
        return {{"delivery", "terrestrial"}, {"frequency", carrier.frequency().hertz()}, {"bandwidth", carrier.bandwidth_hertz()},
            {"generation", carrier.generation() == domain::TerrestrialGeneration::second ? 2u : 1u},
            {"plp", pipe ? Json(pipe->value()) : Json(nullptr)}};
    }
    /// @inheritdoc
    Json visit(const domain::CableMultiplex& carrier) override
    {
        return {{"delivery", "cable"}, {"frequency", carrier.frequency().hertz()}, {"symbolRate", carrier.symbol_rate()}};
    }
    /// @inheritdoc
    Json visit(const domain::SatelliteMultiplex& carrier) override
    {
        std::string_view polarisation;
        switch (carrier.polarisation()) {
        case domain::Polarisation::horizontal: polarisation = "h"; break;
        case domain::Polarisation::vertical: polarisation = "v"; break;
        case domain::Polarisation::left: polarisation = "l"; break;
        case domain::Polarisation::right: polarisation = "r"; break;
        }
        return {{"delivery", "satellite"}, {"frequency", carrier.frequency().hertz()}, {"symbolRate", carrier.symbol_rate()},
            {"polarisation", polarisation}, {"generation", carrier.generation() == domain::SatelliteGeneration::second ? 2u : 1u}};
    }
    /// @inheritdoc
    Json visit(const domain::AtscMultiplex& carrier) override
    {
        return {{"delivery", "atsc"}, {"frequency", carrier.frequency().hertz()}};
    }
};

[[nodiscard]] std::uint64_t unsigned_value(const Json& value, std::uint64_t largest)
{
    if (!value.is_number_unsigned() || value.get<std::uint64_t>() > largest) {
        throw std::invalid_argument("number outside snapshot range");
    }
    return value.get<std::uint64_t>();
}

/// @brief Writes a stream of a service through the component hierarchy's pure visitor.
class ComponentDocument final : public domain::ServiceComponentVisitor<Json> {
public:
    /// @inheritdoc
    Json visit(const domain::VideoComponent& component) override
    {
        return {{"pid", component.pid()}, {"kind", "video"}, {"codec", std::string(names_.name_of(component.codec()))}};
    }
    /// @inheritdoc
    Json visit(const domain::AudioComponent& component) override
    {
        return {{"pid", component.pid()}, {"kind", "audio"}, {"codec", std::string(names_.name_of(component.codec()))},
            {"language", component.language()}, {"purpose", std::string(names_.name_of(component.purpose()))}};
    }
    /// @inheritdoc
    Json visit(const domain::SubtitleComponent& component) override
    {
        return {{"pid", component.pid()}, {"kind", "subtitle"}, {"language", component.language()},
            {"style", std::string(names_.name_of(component.style()))}, {"compositionPage", component.composition_page()},
            {"ancillaryPage", component.ancillary_page()}};
    }
    /// @inheritdoc
    Json visit(const domain::TeletextComponent& component) override
    {
        return {{"pid", component.pid()}, {"kind", "teletext"}, {"language", component.language()},
            {"purpose", std::string(names_.name_of(component.purpose()))}, {"page", component.page()}};
    }
    /// @inheritdoc
    Json visit(const domain::DataComponent& component) override
    {
        return {{"pid", component.pid()}, {"kind", "data"}, {"streamType", component.stream_type()}};
    }

private:
    domain::ServiceVocabulary names_;
};

[[nodiscard]] Json write_details(const domain::ServiceDetails& details)
{
    Json components = nullptr;
    if (details.components) {
        if (details.components->size() > maximum_components) { throw std::invalid_argument("too many components for snapshot"); }
        components = Json::array();
        ComponentDocument document;
        for (const auto& component : *details.components) {
            if (!component) { throw std::invalid_argument("snapshot component missing"); }
            components.push_back(component->accept(document));
        }
    }
    const auto flag = [](const std::optional<bool>& value) { return value ? Json(*value) : Json(nullptr); };
    return {{"serviceType", details.service_type ? Json(*details.service_type) : Json(nullptr)},
        {"kind", std::string(code_of(details.kind))}, {"provider", details.provider}, {"scrambled", flag(details.scrambled)},
        {"highDefinition", flag(details.high_definition)}, {"components", std::move(components)}};
}

[[nodiscard]] std::string read_text(const Json& value, std::size_t longest, std::string_view what)
{
    auto text = value.get<std::string>();
    if (text.size() > longest || text.find('\0') != std::string::npos) { throw std::invalid_argument(std::string(what) + " outside snapshot bound"); }
    return text;
}

[[nodiscard]] std::string read_language(const Json& value)
{
    auto code = read_text(value, 3, "language");
    if (!code.empty() && (code.size() != 3 || !std::ranges::all_of(code, [](char each) { return each >= 'a' && each <= 'z'; }))) {
        throw std::invalid_argument("language outside snapshot bound");
    }
    return code;
}

[[nodiscard]] std::optional<bool> read_flag(const Json& value)
{
    if (value.is_null()) { return std::nullopt; }
    if (!value.is_boolean()) { throw std::invalid_argument("flag outside snapshot range"); }
    return value.get<bool>();
}

using ComponentPtr = std::shared_ptr<const domain::ServiceComponent>;

/// @brief Reads one kind of component from its entry.
using ComponentReader = ComponentPtr (*)(std::uint16_t pid, const Json& entry);

[[nodiscard]] ComponentPtr read_video(std::uint16_t pid, const Json& entry)
{
    const auto codec = domain::ServiceVocabulary().video_codec(entry.at("codec").get<std::string>());
    if (!codec) { throw std::invalid_argument("video codec unknown to snapshot"); }
    return std::make_shared<const domain::VideoComponent>(pid, *codec);
}

[[nodiscard]] ComponentPtr read_audio(std::uint16_t pid, const Json& entry)
{
    const domain::ServiceVocabulary names;
    const auto codec = names.audio_codec(entry.at("codec").get<std::string>());
    const auto purpose = names.audio_purpose(entry.at("purpose").get<std::string>());
    if (!codec || !purpose) { throw std::invalid_argument("audio codec or purpose unknown to snapshot"); }
    return std::make_shared<const domain::AudioComponent>(pid, *codec, read_language(entry.at("language")), *purpose);
}

[[nodiscard]] ComponentPtr read_subtitle(std::uint16_t pid, const Json& entry)
{
    const auto style = domain::ServiceVocabulary().subtitle_style(entry.at("style").get<std::string>());
    if (!style) { throw std::invalid_argument("subtitle style unknown to snapshot"); }
    return std::make_shared<const domain::SubtitleComponent>(pid, read_language(entry.at("language")), *style,
        static_cast<std::uint16_t>(unsigned_value(entry.at("compositionPage"), 65535)),
        static_cast<std::uint16_t>(unsigned_value(entry.at("ancillaryPage"), 65535)));
}

[[nodiscard]] ComponentPtr read_teletext(std::uint16_t pid, const Json& entry)
{
    const auto purpose = domain::ServiceVocabulary().teletext_purpose(entry.at("purpose").get<std::string>());
    const auto page = unsigned_value(entry.at("page"), 899);
    if (!purpose || page < 100) { throw std::invalid_argument("teletext purpose or page outside snapshot range"); }
    return std::make_shared<const domain::TeletextComponent>(pid, read_language(entry.at("language")), *purpose, static_cast<std::uint16_t>(page));
}

[[nodiscard]] ComponentPtr read_data(std::uint16_t pid, const Json& entry)
{
    return std::make_shared<const domain::DataComponent>(pid, static_cast<std::uint8_t>(unsigned_value(entry.at("streamType"), 255)));
}

// Each kind a snapshot may name is read by the function on its row.
constexpr std::array<std::pair<std::string_view, ComponentReader>, 5> component_readers{{
    {"video", &read_video}, {"audio", &read_audio}, {"subtitle", &read_subtitle}, {"teletext", &read_teletext}, {"data", &read_data}}};

[[nodiscard]] ComponentPtr read_component(const Json& entry)
{
    const auto pid = unsigned_value(entry.at("pid"), 0x1FFF);
    const auto kind = entry.at("kind").get<std::string>();
    const auto reader = std::ranges::find(component_readers, kind, &std::pair<std::string_view, ComponentReader>::first);
    if (reader == component_readers.end()) { throw std::invalid_argument("component kind unknown to snapshot"); }
    return reader->second(static_cast<std::uint16_t>(pid), entry);
}

[[nodiscard]] domain::ServiceDetails read_details(const Json& document)
{
    if (!document.is_object()) { throw std::invalid_argument("service details outside snapshot range"); }
    domain::ServiceDetails details;
    if (const auto& type = document.at("serviceType"); !type.is_null()) { details.service_type = static_cast<std::uint8_t>(unsigned_value(type, 255)); }
    const auto kind = domain::ServiceVocabulary().service_kind(document.at("kind").get<std::string>());
    if (!kind) { throw std::invalid_argument("service kind unknown to snapshot"); }
    details.kind = *kind;
    details.provider = read_text(document.at("provider"), maximum_name, "provider");
    details.scrambled = read_flag(document.at("scrambled"));
    details.high_definition = read_flag(document.at("highDefinition"));
    const auto& components = document.at("components");
    if (components.is_null()) { return details; }
    if (!components.is_array() || components.size() > maximum_components) { throw std::invalid_argument("component count outside snapshot bound"); }
    auto& read = details.components.emplace();
    for (const auto& each : components) { read.push_back(read_component(each)); }
    return details;
}

[[nodiscard]] std::shared_ptr<const domain::Multiplex> read_carrier(const Json& carrier)
{
    const auto delivery = carrier.at("delivery").get<std::string>();
    const auto hz = unsigned_value(carrier.at("frequency"), std::numeric_limits<std::uint64_t>::max());
    std::string text;
    if (delivery == "terrestrial") {
        const auto generation = unsigned_value(carrier.at("generation"), 2);
        if (generation == 0) { throw std::invalid_argument("unknown terrestrial generation"); }
        const auto bandwidth = unsigned_value(carrier.at("bandwidth"), std::numeric_limits<std::uint32_t>::max());
        text = std::format("{}:{}:{}", generation == 2 ? "t2" : "t", hz, bandwidth);
        const auto& plp = carrier.at("plp");
        if (!plp.is_null()) {
            if (generation != 2) { throw std::invalid_argument("pipe requires second generation"); }
            text += std::format(":{}", unsigned_value(plp, 255));
        }
    } else if (delivery == "cable") {
        text = std::format("c:{}:{}", hz, unsigned_value(carrier.at("symbolRate"), std::numeric_limits<std::uint32_t>::max()));
    } else if (delivery == "satellite") {
        const auto generation = unsigned_value(carrier.at("generation"), 2);
        if (generation == 0) { throw std::invalid_argument("unknown satellite generation"); }
        text = std::format("s:{}:{}:{}{}", hz, carrier.at("polarisation").get<std::string>(),
            unsigned_value(carrier.at("symbolRate"), std::numeric_limits<std::uint32_t>::max()), generation == 2 ? ":2" : "");
    } else if (delivery == "atsc") {
        text = std::format("a:{}", hz);
    } else {
        throw std::invalid_argument("unknown delivery in snapshot");
    }
    const auto parsed = application::CarrierGrammar::parse(text);
    if (!parsed) { throw std::invalid_argument("snapshot carrier refused"); }
    return parsed->multiplex();
}

struct Snapshot {
    std::vector<Channel> channels;
    std::uint64_t generation;
};

[[nodiscard]] Snapshot read_snapshot(const Json& document)
{
    const auto stored_version = unsigned_value(document.at("version"), std::numeric_limits<unsigned>::max());
    if (stored_version != legacy_version && stored_version != numbered_version && stored_version != version) {
        throw std::invalid_argument("snapshot version unsupported");
    }
    const auto generation = stored_version == legacy_version ? std::uint64_t{0} :
        unsigned_value(document.at("scanGeneration"), (std::numeric_limits<std::uint64_t>::max)());
    const auto& entries = document.at("channels");
    if (!entries.is_array() || entries.size() > maximum_channels) {
        throw std::invalid_argument("snapshot channel count outside bound");
    }
    std::set<std::uint32_t> numbers;
    std::set<std::tuple<std::uint16_t, std::uint16_t, std::uint16_t>> services;
    std::vector<Channel> channels;
    channels.reserve(entries.size());
    for (const auto& entry : entries) {
        const auto number = static_cast<std::uint32_t>(unsigned_value(entry.at("number"), std::numeric_limits<std::uint32_t>::max()));
        const auto network = static_cast<std::uint16_t>(unsigned_value(entry.at("network"), 65535));
        const auto transport = static_cast<std::uint16_t>(unsigned_value(entry.at("transport"), 65535));
        const auto service = static_cast<std::uint16_t>(unsigned_value(entry.at("service"), 65535));
        if (number == 0 || !numbers.insert(number).second || !services.emplace(network, transport, service).second) {
            throw std::invalid_argument("duplicate or zero assigned channel number or identity");
        }
        auto name = entry.at("name").get<std::string>();
        if (name.size() > maximum_name || name.find('\0') != std::string::npos) {
            throw std::invalid_argument("snapshot channel name outside bound");
        }
        std::optional<domain::Lcn> lcn;
        const auto& stored_lcn = entry.at("lcn");
        if (!stored_lcn.is_null()) {
            const auto value = domain::Lcn::from(static_cast<int>(unsigned_value(stored_lcn, domain::Lcn::highest)));
            if (!value) { throw std::invalid_argument("snapshot LCN refused"); }
            lcn = *value;
        }
        auto carrier = read_carrier(entry.at("carrier"));
        const auto identity = application::MultiplexKeyReader().read(*carrier);
        // A snapshot before version three describes no service beyond its name.
        auto details = stored_version == version ? read_details(entry.at("details")) : domain::ServiceDetails{};
        channels.push_back(Channel{application::NumberedService{application::ScannedService{
            network, transport, domain::ServiceId(service), lcn, std::move(name), identity, std::move(details)}, number}, std::move(carrier)});
    }
    return {std::move(channels), generation};
}

[[nodiscard]] Json write_channels(std::span<const Channel> channels, std::uint64_t generation)
{
    if (channels.size() > maximum_channels) { throw std::invalid_argument("too many channels for snapshot"); }
    Json entries = Json::array();
    CarrierDocument carrier;
    for (const auto& channel : channels) {
        if (!channel.carrier) { throw std::invalid_argument("channel has no carrier"); }
        const auto& service = channel.numbered.service;
        if (service.carrier && *service.carrier != application::MultiplexKeyReader().read(*channel.carrier)) {
            throw std::invalid_argument("snapshot service and tuning carrier disagree");
        }
        entries.push_back({{"number", channel.numbered.number}, {"network", service.original_network}, {"transport", service.transport_stream},
            {"service", service.service.value()}, {"lcn", service.lcn ? Json(service.lcn->value()) : Json(nullptr)}, {"name", service.name},
            {"carrier", channel.carrier->accept(carrier)}, {"details", write_details(service.details)}});
    }
    return {{"version", version}, {"scanGeneration", generation}, {"channels", std::move(entries)}};
}

} // namespace

FileLineupPersistence::FileLineupPersistence(std::filesystem::path directory, std::shared_ptr<spdlog::logger> logger, SnapshotWriter writer)
    : path_(std::move(directory) / "lineup.json"), logger_(std::move(logger)), writer_(std::move(writer))
{
    if (!logger_) { throw std::invalid_argument("lineup snapshot logger"); }
}

void FileLineupPersistence::warn_once(std::string_view reason) noexcept
{
    try {
        if (warned_.insert(std::string(reason)).second) {
            SPDLOG_LOGGER_WARN(logger_, "Lineup snapshot {}.", reason);
        }
    } catch (...) {}
}

void FileLineupPersistence::note_cause(std::string_view cause) noexcept
{
    try { SPDLOG_LOGGER_DEBUG(logger_, "Lineup snapshot cause: {}.", cause); } catch (...) {}
}

void FileLineupPersistence::note_handled() noexcept
{
    try { note_cause(application::HandledException().text()); } catch (...) {}
}

bool FileLineupPersistence::reject_file() noexcept
{
    try {
        std::error_code error;
        for (unsigned attempt = 0; attempt < 100; ++attempt) {
            auto rejected = path_;
            rejected += attempt == 0 ? ".rejected" : ".rejected." + std::to_string(attempt);
            if (!std::filesystem::exists(std::filesystem::symlink_status(rejected, error))
                && (error == std::errc::no_such_file_or_directory || !error)) {
                error.clear();
                std::filesystem::rename(path_, rejected, error);
                return !error;
            }
            if (error) { return false; }
        }
    } catch (...) {}
    return false;
}

std::vector<Channel> FileLineupPersistence::load() noexcept
{
    try {
        const std::scoped_lock lock(mutex_);
        std::error_code error;
        if (!std::filesystem::exists(path_, error)) {
            if (error) { warn_once("cannot be inspected"); }
            return {};
        }
        if (!std::filesystem::is_regular_file(path_, error) || error) {
            warn_once("is not a readable regular file");
            return {};
        }
        std::ifstream input(path_, std::ios::binary);
        if (!input) { warn_once("cannot be opened"); return {}; }
        std::string contents(maximum_bytes + 1, '\0');
        input.read(contents.data(), static_cast<std::streamsize>(contents.size()));
        contents.resize(static_cast<std::size_t>(input.gcount()));
        const bool read_failed = input.bad() || (!input.eof() && input.fail());
        input.close();
        if (read_failed) { warn_once("cannot be read"); return {}; }
        try {
            if (contents.size() > maximum_bytes) { throw std::invalid_argument("snapshot oversized"); }
            std::map<int, std::set<std::string>> object_keys;
            auto bounded = [&object_keys](int depth, Json::parse_event_t event, Json& parsed) {
                if (depth > 8) { throw std::invalid_argument("snapshot nesting exceeds bound"); }
                if (event == Json::parse_event_t::object_start) { object_keys[depth + 1].clear(); }
                if (event == Json::parse_event_t::key && !object_keys[depth].insert(parsed.get<std::string>()).second) {
                    throw std::invalid_argument("duplicate snapshot key");
                }
                if (event == Json::parse_event_t::object_end) { object_keys.erase(depth + 1); }
                return true;
            };
            auto snapshot = read_snapshot(Json::parse(contents, bounded));
            generation_.store((std::max)(generation_.load(), snapshot.generation));
            return std::move(snapshot.channels);
        } catch (const Json::exception&) {
            // Parser text quotes its input; only the kind is logged.
            note_cause("malformed JSON");
        } catch (const std::invalid_argument& refused) {
            note_cause(refused.what());
        }
        warn_once(reject_file() ? "is malformed or unsupported; kept aside" : "is malformed or unsupported; could not keep it aside");
    } catch (...) {
        // An operational failure does not make the stored contents malformed.
        note_handled();
        try { SPDLOG_LOGGER_WARN(logger_, "Lineup snapshot could not be read; kept in place."); } catch (...) {}
    }
    return {};
}

std::uint64_t FileLineupPersistence::generation() const noexcept
{
    return generation_.load();
}

std::expected<std::uint64_t, application::ScanGenerationError> FileLineupPersistence::begin_scan(std::span<const Channel> channels) noexcept
{
    try {
        const std::scoped_lock lock(mutex_);
        const auto previous = generation_.load();
        if (previous == (std::numeric_limits<std::uint64_t>::max)()) {
            return std::unexpected(application::ScanGenerationError::exhausted);
        }
        const auto next = previous + 1;
        if (const auto stored = persist(channels, next); !stored) {
            if (stored.error().replaced) { generation_.store(next); }
            warn_once(stored.error().replaced ? "replaced, but the next scan generation could not be flushed" : "could not persist the next scan generation");
            return std::unexpected(application::ScanGenerationError::storage_refused);
        }
        generation_.store(next);
        return next;
    } catch (...) {
        note_handled();
        return std::unexpected(application::ScanGenerationError::storage_refused);
    }
}

std::expected<void, std::string_view> FileLineupPersistence::save(std::span<const Channel> channels) noexcept
{
    if (channels.empty()) { return {}; }
    try {
        const std::scoped_lock lock(mutex_);
        const auto stored = persist(channels, generation_.load());
        if (!stored) { return std::unexpected(stored.error().reason); }
        return {};
    } catch (...) {
        note_handled();
        return std::unexpected("lineup snapshot could not be saved");
    }
}

std::expected<void, SnapshotWriteFailure> FileLineupPersistence::persist(std::span<const Channel> channels, std::uint64_t generation) noexcept
{
    try {
        auto document = write_channels(channels, generation);
        // Apply the same invariants before writing and restoring.
        static_cast<void>(read_snapshot(document));
        const auto contents = document.dump();
        if (contents.size() > maximum_bytes) { throw std::invalid_argument("snapshot oversized"); }
        return writer_ ? writer_(path_, contents) : AtomicSnapshotFile(path_).replace(contents);
    } catch (...) {
        note_handled();
        return std::unexpected(SnapshotWriteFailure{"lineup snapshot could not be prepared or written", false});
    }
}

} // namespace qvn::host
