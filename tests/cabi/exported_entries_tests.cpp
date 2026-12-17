/// @file
/// One case for each exported function of the C interface that the other cases leave out, over a session with a fake backend.
/// Every wait is a guard of ten seconds on a condition, and every case makes its own state, so the order of the cases is free.
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <expected>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "../application/synthetic_service.hpp"
#include "../application/teletext_service_stream.hpp"
#include "../support/device_passport_fixtures.hpp"
#include "../support/eventually.hpp"
#include "domain/service_component.hpp"
#include "fixtures.hpp"

using namespace std::chrono_literals;
using qvn::cabi::testing::handle_of;
using qvn::cabi::testing::open_handle;
using qvn::cabi::testing::restored_channel;
using qvn::cabi::testing::three_channels;

namespace {

/// @brief How long a wait lasts at most.
constexpr auto guard = 10s;
/// @brief The address of the page 110 of the magazine 1.
constexpr std::uint32_t page_110 = QVN_TELETEXT_ADDRESS(1, 0x10);

/// @brief Makes the state of a fake backend.
/// @return The state.
std::shared_ptr<qvn::testing::FakeBackendState> new_state()
{
    return std::make_shared<qvn::testing::FakeBackendState>();
}

/// @brief Waits for a condition, for at most the guard.
/// @tparam Condition The callable that tells whether the condition holds.
/// @param condition The condition.
/// @return `true` if the condition held in time; otherwise `false`.
template <typename Condition>
bool until(Condition condition)
{
    return qvn::testing::eventually(std::move(condition), guard);
}

/// @brief Answers the passport of every device, or the failure a case asks for.
class ScriptedPassport final : public qvn::application::DeviceCapabilityProbe {
public:
    /// @brief The failure to answer; none answers a passport.
    std::atomic<int> failure{-1};

    /// @inheritdoc
    [[nodiscard]] std::expected<qvn::application::DevicePassport, qvn::application::TunerError> probe(const qvn::application::TunerDevice&, std::size_t) const override
    {
        if (const int code = failure.load(); code >= 0) { return std::unexpected(static_cast<qvn::application::TunerError>(code)); }
        return qvn::testing::bare_passport();
    }
};

/// @brief Gives a probe that stays in the hands of the case while the session holds it.
class SharedPassport final : public qvn::application::DeviceCapabilityProbe {
public:
    /// @brief Makes a probe over the one the case holds.
    /// @param inner The probe the case holds.
    explicit SharedPassport(std::shared_ptr<ScriptedPassport> inner) : inner_(std::move(inner)) {}

    /// @inheritdoc
    [[nodiscard]] std::expected<qvn::application::DevicePassport, qvn::application::TunerError> probe(const qvn::application::TunerDevice& device, std::size_t ordinal) const override
    {
        return inner_->probe(device, ordinal);
    }

private:
    /// @brief The probe the case holds.
    std::shared_ptr<ScriptedPassport> inner_;
};

/// @brief Makes a channel that lists a teletext stream on a packet identifier.
/// @param number The channel number.
/// @param service The service identifier.
/// @param pid The packet identifier of the teletext.
/// @return The channel.
qvn::application::Channel teletext_channel(std::uint32_t number, std::uint16_t service, std::uint16_t pid)
{
    qvn::application::ScannedService scanned{1, 1, qvn::domain::ServiceId(service), std::nullopt, "Televideo"};
    scanned.details.components = std::vector<std::shared_ptr<const qvn::domain::ServiceComponent>>{
        std::make_shared<const qvn::domain::TeletextComponent>(pid, "ita", qvn::domain::TeletextPurpose::initial, 100)};
    return qvn::application::Channel{qvn::application::NumberedService{std::move(scanned), number},
        std::make_shared<qvn::domain::TerrestrialMultiplex>(*qvn::domain::Frequency::from_hertz(546'000'000), 8'000'000, std::nullopt)};
}

/// @brief Makes a channel whose line-up entry describes a picture and a sound and no teletext, as a scan that read its programme map would.
/// @param number The channel number.
/// @param service The service identifier.
/// @return The channel.
qvn::application::Channel channel_without_teletext(std::uint32_t number, std::uint16_t service)
{
    using namespace qvn::domain;
    qvn::application::ScannedService scanned{1, 1, ServiceId(service), std::nullopt, "Rete"};
    scanned.details.components = std::vector<std::shared_ptr<const ServiceComponent>>{
        std::make_shared<const VideoComponent>(0x100, VideoCodec::mpeg2),
        std::make_shared<const AudioComponent>(0x101, AudioCodec::mpeg, "ita", AudioPurpose::unspecified)};
    return qvn::application::Channel{qvn::application::NumberedService{std::move(scanned), number},
        std::make_shared<TerrestrialMultiplex>(*Frequency::from_hertz(546'000'000), 8'000'000, std::nullopt)};
}

/// @brief Makes a channel whose line-up entry describes six components, as a scan that read its programme map would.
/// @param number The channel number.
/// @param service The service identifier.
/// @return The channel.
qvn::application::Channel described_channel(std::uint32_t number, std::uint16_t service)
{
    using namespace qvn::domain;
    qvn::application::ScannedService scanned{1, 1, ServiceId(service), std::nullopt, "Rete"};
    scanned.details.components = std::vector<std::shared_ptr<const ServiceComponent>>{
        std::make_shared<const VideoComponent>(0x100, VideoCodec::mpeg2),
        std::make_shared<const AudioComponent>(0x101, AudioCodec::mpeg, "ita", AudioPurpose::unspecified),
        std::make_shared<const AudioComponent>(0x102, AudioCodec::mpeg, "eng", AudioPurpose::unspecified),
        std::make_shared<const SubtitleComponent>(0x103, "ita", SubtitleStyle::normal, 1, 2),
        std::make_shared<const TeletextComponent>(0x104, "ita", TeletextPurpose::initial, 100),
        std::make_shared<const DataComponent>(0x105, 0x0B)};
    return qvn::application::Channel{qvn::application::NumberedService{std::move(scanned), number},
        std::make_shared<TerrestrialMultiplex>(*Frequency::from_hertz(546'000'000), 8'000'000, std::nullopt)};
}

/// @brief Opens a session over the channels, with the probe the case holds when it gives one.
/// @param state What the fake backend shares with the case.
/// @param channels The channels the persistence restores.
/// @param passport The probe the case holds, or null.
/// @return The handle.
qvn::cabi::testing::SessionHandle open_with(const std::shared_ptr<qvn::testing::FakeBackendState>& state, std::vector<qvn::application::Channel> channels,
    std::shared_ptr<ScriptedPassport> passport = nullptr)
{
    auto dependencies = qvn::testing::dependencies_for(state, std::move(channels));
    if (passport) { dependencies.probe = std::make_unique<SharedPassport>(std::move(passport)); }
    return handle_of(qvn::testing::session_from(std::move(dependencies)));
}

/// @brief Keeps the events a subscription to the teletext delivers.
struct Heard {
    /// @brief What a case reads of an event after the call that carried it.
    struct Event {
        /// @brief The size the library gave the record.
        std::uint32_t struct_size;
        /// @brief The kind of the event.
        std::uint32_t kind;
        /// @brief The address of the page.
        std::uint32_t address;
        /// @brief The sub-code of the page.
        std::uint32_t subcode;
        /// @brief The reason the subscription ended.
        std::uint32_t end_reason;
        /// @brief The sequence of the event in its subscription.
        std::uint64_t event_sequence;
        /// @brief The start of the cue, in ticks.
        std::uint64_t start_ticks;
        /// @brief The duration of the cue, in ticks.
        std::uint64_t duration_ticks;
        /// @brief The lines of the cue.
        std::vector<std::string> lines;
    };

    /// @brief Guards the events.
    std::mutex mutex;
    /// @brief Signals a new event.
    std::condition_variable changed;
    /// @brief The events heard, in order.
    std::vector<Event> events;

    /// @brief The function the library calls.
    /// @param user The `Heard` of the case.
    /// @param event The record, valid during the call only.
    static void keep(void* user, const qvn_teletext_event* event)
    {
        auto& heard = *static_cast<Heard*>(user);
        Event copy{event->struct_size, event->kind, event->address, event->subcode, event->end_reason, event->event_sequence, event->start_ticks, event->duration_ticks, {}};
        for (std::uint32_t at = 0; event->lines != nullptr && at < event->line_count; ++at) { copy.lines.emplace_back(event->lines[at]); }
        {
            const std::scoped_lock lock(heard.mutex);
            heard.events.push_back(std::move(copy));
        }
        heard.changed.notify_all();
    }

    /// @brief Waits for an event the predicate accepts.
    /// @tparam Accepts The callable that tells whether an event is the one.
    /// @param accepts The predicate.
    /// @return `true` if such an event came in time; otherwise `false`.
    template <typename Accepts>
    bool wait_for(Accepts accepts)
    {
        std::unique_lock lock(mutex);
        return changed.wait_for(lock, guard, [&] {
            for (const auto& event : events) { if (accepts(event)) { return true; } }
            return false;
        });
    }

    /// @brief Counts the events heard.
    /// @return The count.
    std::size_t count()
    {
        const std::scoped_lock lock(mutex);
        return events.size();
    }
};

/// @brief Owns a subscription and destroys it.
using SubscriptionHandle = std::unique_ptr<qvn_teletext_subscription, decltype(&qvn_teletext_subscription_destroy)>;

/// @brief Subscribes and stops the case when it fails.
/// @param session The session.
/// @param channel The channel.
/// @param feed What the subscription hears: pages or cues.
/// @param cue_address The page whose cues are heard.
/// @param heard Receives the events.
/// @return The subscription.
SubscriptionHandle subscribe(qvn_session* session, std::uint32_t channel, std::uint32_t feed, std::uint32_t cue_address, Heard& heard)
{
    qvn_teletext_subscription* subscription = nullptr;
    REQUIRE(qvn_session_teletext_subscribe(session, channel, feed, cue_address, &Heard::keep, &heard, &subscription) == QVN_STATUS_OK);
    REQUIRE(subscription != nullptr);
    return SubscriptionHandle(subscription, &qvn_teletext_subscription_destroy);
}

/// @brief Writes the header of one more page, which completes and clears the page before it.
/// @param pid The packet identifier of the teletext.
/// @param magazine The magazine.
/// @param page The page number.
/// @param counter The continuity counter of the first packet.
/// @return The transport packets.
std::vector<std::uint8_t> next_header(std::uint16_t pid, unsigned magazine, std::uint8_t page, std::uint8_t counter)
{
    const qvn::testing::TeletextStreamBuilder stream;
    const qvn::testing::TeletextPageBuilder pages;
    std::vector<std::uint8_t> all;
    for (const auto& each : stream.transport(pid, stream.pes({stream.unit(magazine, 0, pages.header_data(page, 0))}, true, 0, 900'000), counter)) {
        all.insert(all.end(), each.begin(), each.end());
    }
    return all;
}

/// @brief Hands the transport packets a teletext channel sends to the stream the session has open.
/// @param state What the fake backend shares with the case.
/// @param packets The packets.
void send(const std::shared_ptr<qvn::testing::FakeBackendState>& state, const std::vector<std::uint8_t>& packets)
{
    REQUIRE(until([&] { return state->publishing.load() != nullptr; }));
    state->publishing.load()->publish(packets);
}

} // namespace

TEST_CASE("A channel identity is read from its text, and any other text, null pointer or longer number is refused", "[cabi][exports][identity]")
{
    std::uint32_t network = 99;
    std::uint32_t transport = 99;
    std::uint32_t service = 99;

    REQUIRE(qvn_channel_identity_parse("1.2.3", &network, &transport, &service) == QVN_STATUS_OK);
    CHECK((network == 1 && transport == 2 && service == 3));
    REQUIRE(qvn_channel_identity_parse("0.0.0", &network, &transport, &service) == QVN_STATUS_OK);
    CHECK((network == 0 && transport == 0 && service == 0));
    REQUIRE(qvn_channel_identity_parse("65535.65535.65535", &network, &transport, &service) == QVN_STATUS_OK);
    CHECK((network == 65535 && transport == 65535 && service == 65535));

    for (const char* text : {"", "1", "1.2", "1.2.3.4", "1..3", ".2.3", "1.2.", "65536.1.1", "1.65536.1", "1.1.65536", "-1.2.3", "+1.2.3", " 1.2.3", "1.2.3 ",
             "a.b.c", "1,2,3", "0x1.2.3", "00000000001.2.3", "1.2.3\n", "99999999999999999999.1.1"}) {
        INFO("text '" << text << "'");
        CHECK(qvn_channel_identity_parse(text, &network, &transport, &service) == QVN_STATUS_INVALID_CHANNEL_IDENTITY);
    }
    CHECK(qvn_channel_identity_parse(nullptr, &network, &transport, &service) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_channel_identity_parse("1.2.3", nullptr, &transport, &service) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_channel_identity_parse("1.2.3", &network, nullptr, &service) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_channel_identity_parse("1.2.3", &network, &transport, nullptr) == QVN_STATUS_INVALID_ARGUMENT);
}

TEST_CASE("A channel is opened by the identity of its service with the options the caller gives, and each refusal leaves no stream", "[cabi][exports][identity]")
{
    const auto session = open_handle(new_state(), three_channels());
    qvn_stream* stream = reinterpret_cast<qvn_stream*>(1);

    REQUIRE(qvn_session_open_channel_by_identity(session.get(), 1, 1, 3, nullptr, &stream) == QVN_STATUS_OK);
    REQUIRE(stream != nullptr);
    qvn_stream_destroy(stream);

    stream = reinterpret_cast<qvn_stream*>(1);
    CHECK(qvn_session_open_channel_by_identity(session.get(), 1, 1, 99, nullptr, &stream) == QVN_STATUS_UNKNOWN_CHANNEL);
    CHECK(stream == nullptr);
    stream = reinterpret_cast<qvn_stream*>(1);
    CHECK(qvn_session_open_channel_by_identity(session.get(), 65536, 1, 3, nullptr, &stream) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(stream == nullptr);
    CHECK(qvn_session_open_channel_by_identity(nullptr, 1, 1, 3, nullptr, &stream) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_session_open_channel_by_identity(session.get(), 1, 1, 3, nullptr, nullptr) == QVN_STATUS_INVALID_ARGUMENT);

    qvn_open_options options{};
    REQUIRE(qvn_open_options_init(&options) == QVN_STATUS_OK);
    qvn_component_selector selector{};
    selector.struct_size = sizeof selector;
    selector.kind = QVN_COMPONENT_AUDIO;
    options.selectors = &selector;
    options.selector_count = 1;
    REQUIRE(qvn_session_open_channel_by_identity(session.get(), 1, 1, 3, &options, &stream) == QVN_STATUS_OK);
    qvn_stream_destroy(stream);

    // Too many, none, a small selector, a small structure.
    options.selector_count = 17;
    CHECK(qvn_session_open_channel_by_identity(session.get(), 1, 1, 3, &options, &stream) == QVN_STATUS_INVALID_COMPONENT_SELECTION);
    CHECK(stream == nullptr);
    options.selector_count = 1;
    options.selectors = nullptr;
    CHECK(qvn_session_open_channel_by_identity(session.get(), 1, 1, 3, &options, &stream) == QVN_STATUS_INVALID_ARGUMENT);
    options.selectors = &selector;
    options.selector_size = 8;
    CHECK(qvn_session_open_channel_by_identity(session.get(), 1, 1, 3, &options, &stream) == QVN_STATUS_INVALID_ARGUMENT);
    options.selector_size = sizeof selector;
    options.struct_size = 4;
    CHECK(qvn_session_open_channel_by_identity(session.get(), 1, 1, 3, &options, &stream) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(stream == nullptr);
}

TEST_CASE("The components a stream lists are read one by one, as far as the caller's structure goes", "[cabi][exports][components]")
{
    const auto state = new_state();
    const auto session = open_with(state, {described_channel(5, 1)});
    qvn_stream* stream = nullptr;
    REQUIRE(qvn_session_open_channel_ex(session.get(), 5, nullptr, &stream) == QVN_STATUS_OK);
    const std::unique_ptr<qvn_stream, decltype(&qvn_stream_destroy)> held(stream, &qvn_stream_destroy);
    const qvn::testing::synthetic::Source source{0x101, {{0x100, "video", ""}, {0x101, "audio", "ita"}, {0x102, "audio", "eng"}, {0x103, "subtitle", "ita"},
        {0x104, "teletext", "ita"}, {0x105, "data", ""}}};
    send(state, qvn::testing::synthetic::stream_of(source));
    std::array<std::uint8_t, 8 * QVN_TRANSPORT_PACKET_SIZE> buffer{};
    std::uint64_t written = 0;
    std::uint32_t end = 0;
    REQUIRE(qvn_stream_read(stream, buffer.data(), buffer.size(), 10'000, &written, &end) == QVN_STATUS_OK);
    REQUIRE(written > 0);

    qvn_components* components = nullptr;
    REQUIRE(until([&] {
        qvn_components_destroy(components);
        components = nullptr;
        return qvn_stream_components(stream, &components) == QVN_STATUS_OK && qvn_components_count(components) == 6;
    }));

    const std::uint32_t kinds[] = {QVN_COMPONENT_VIDEO, QVN_COMPONENT_AUDIO, QVN_COMPONENT_AUDIO, QVN_COMPONENT_SUBTITLE, QVN_COMPONENT_TELETEXT, QVN_COMPONENT_DATA};
    const std::uint32_t pids[] = {0x100, 0x101, 0x102, 0x103, 0x104, 0x105};
    const char* const languages[] = {"", "ita", "eng", "ita", "ita", ""};
    for (std::uint64_t index = 0; index < 6; ++index) {
        qvn_component component{};
        component.struct_size = sizeof component;
        REQUIRE(qvn_components_get(components, index, &component) == QVN_STATUS_OK);
        CHECK(component.struct_size == sizeof component);
        CHECK(component.kind == kinds[index]);
        CHECK(component.pid == pids[index]);
        CHECK(std::string(component.language) == languages[index]);
    }

    qvn_component component{};
    component.struct_size = sizeof component;
    CHECK(qvn_components_get(components, 6, &component) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_components_get(nullptr, 0, &component) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_components_get(components, 0, nullptr) == QVN_STATUS_INVALID_ARGUMENT);
    component.struct_size = 8;
    CHECK(qvn_components_get(components, 0, &component) == QVN_STATUS_INVALID_ARGUMENT);

    // A larger structure keeps its tail and its own size.
    std::array<unsigned char, sizeof(qvn_component) + 16> larger{};
    larger.fill(0xAB);
    const auto larger_size = static_cast<std::uint32_t>(larger.size());
    std::memcpy(larger.data(), &larger_size, sizeof larger_size);
    REQUIRE(qvn_components_get(components, 1, reinterpret_cast<qvn_component*>(larger.data())) == QVN_STATUS_OK);
    std::uint32_t kept_size = 0;
    std::memcpy(&kept_size, larger.data(), sizeof kept_size);
    CHECK(kept_size == larger.size());
    for (std::size_t at = sizeof(qvn_component); at < larger.size(); ++at) { CHECK(larger[at] == 0xAB); }

    qvn_components_destroy(components);
}

TEST_CASE("A probe takes the free tuner, is retuned by a second start, and gives the tuner up when it is stopped or taken", "[cabi][exports][probe]")
{
    const auto state = new_state();
    const auto session = open_handle(state, three_channels());
    const auto use_of_tuner = [&](std::uint64_t index) {
        qvn_tuners* tuners = nullptr;
        REQUIRE(qvn_session_tuners(session.get(), &tuners) == QVN_STATUS_OK);
        qvn_tuner tuner{};
        tuner.struct_size = sizeof tuner;
        REQUIRE(qvn_tuners_get(tuners, index, &tuner) == QVN_STATUS_OK);
        qvn_tuners_destroy(tuners);
        return tuner.use;
    };
    std::uint64_t index = 99;

    CHECK(qvn_session_start_probe(nullptr, "546000000", &index) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_session_start_probe(session.get(), nullptr, &index) == QVN_STATUS_INVALID_ARGUMENT);
    for (const char* text : {"", "banana", "t:546000000:8000000:1:9", "c:546000000", "s:11000000:x:27500"}) {
        INFO("carrier '" << text << "'");
        index = 99;
        CHECK(qvn_session_start_probe(session.get(), text, &index) == QVN_STATUS_INVALID_CARRIER);
        CHECK(index == 0);
    }
    CHECK(use_of_tuner(0) == QVN_TUNER_FREE);

    REQUIRE(qvn_session_start_probe(session.get(), "546000000", &index) == QVN_STATUS_OK);
    CHECK(index == 0);
    CHECK(use_of_tuner(0) == QVN_TUNER_PROBING);
    REQUIRE(qvn_session_start_probe(session.get(), "t:546000000:7000000", nullptr) == QVN_STATUS_OK);
    CHECK(use_of_tuner(0) == QVN_TUNER_PROBING);
    CHECK(qvn_session_stop_probe(session.get()) == QVN_STATUS_OK);
    CHECK(use_of_tuner(0) == QVN_TUNER_FREE);
    CHECK(qvn_session_stop_probe(session.get()) == QVN_STATUS_OK);
    CHECK(qvn_session_stop_probe(nullptr) == QVN_STATUS_INVALID_ARGUMENT);

    // A viewer takes the tuner; a probe is refused.
    REQUIRE(qvn_session_start_probe(session.get(), "546000000", &index) == QVN_STATUS_OK);
    qvn_stream* stream = nullptr;
    REQUIRE(qvn_session_open_channel(session.get(), 3, &stream) == QVN_STATUS_OK);
    CHECK(use_of_tuner(0) == QVN_TUNER_VIEWING);
    index = 99;
    CHECK(qvn_session_start_probe(session.get(), "546000000", &index) == QVN_STATUS_TUNER_BUSY);
    CHECK(index == 0);
    CHECK(qvn_session_stop_probe(session.get()) == QVN_STATUS_OK);
    CHECK(use_of_tuner(0) == QVN_TUNER_VIEWING);
    qvn_stream_destroy(stream);
    CHECK(use_of_tuner(0) == QVN_TUNER_FREE);
}

TEST_CASE("The passport of a device is a text of the document, and every refusal of the list, the probe and the platform has its status", "[cabi][exports][passport]")
{
    const auto state = new_state();
    {
        const std::scoped_lock lock(state->mutex);
        state->devices = {qvn::application::TunerDevice{"/dev/dvb/adapter0/frontend0", "", {"DVB-T"}, std::nullopt, std::nullopt}};
    }
    const auto passport = std::make_shared<ScriptedPassport>();
    const auto session = open_with(state, {}, passport);
    qvn_text* text = reinterpret_cast<qvn_text*>(1);

    REQUIRE(qvn_session_passport(session.get(), 0, &text) == QVN_STATUS_OK);
    REQUIRE(text != nullptr);
    const std::string document(qvn_text_data(text), qvn_text_size(text));
    CHECK(document.starts_with('{'));
    CHECK(document.contains("\"schema\""));
    CHECK(document.contains("\"platform\""));
    qvn_text_destroy(text);

    text = reinterpret_cast<qvn_text*>(1);
    CHECK(qvn_session_passport(session.get(), 7, &text) == QVN_STATUS_UNKNOWN_DEVICE);
    CHECK(text == nullptr);
    CHECK(qvn_session_passport(session.get(), 0xFFFFFFFFFFFFFFFFULL, &text) == QVN_STATUS_UNKNOWN_DEVICE);
    CHECK(qvn_session_passport(nullptr, 0, &text) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_session_passport(session.get(), 0, nullptr) == QVN_STATUS_INVALID_ARGUMENT);

    passport->failure = static_cast<int>(qvn::application::TunerError::busy);
    text = reinterpret_cast<qvn_text*>(1);
    CHECK(qvn_session_passport(session.get(), 0, &text) == QVN_STATUS_TUNER_BUSY);
    CHECK(text == nullptr);
    passport->failure = static_cast<int>(qvn::application::TunerError::failed);
    CHECK(qvn_session_passport(session.get(), 0, &text) == QVN_STATUS_TUNER_FAILED);
    passport->failure = -1;

    {
        const std::scoped_lock lock(state->mutex);
        state->inventory_failure = qvn::application::TunerError::busy;
    }
    CHECK(qvn_session_passport(session.get(), 0, &text) == QVN_STATUS_TUNER_BUSY);
    {
        const std::scoped_lock lock(state->mutex);
        state->inventory_failure.reset();
        state->devices.clear();
    }
    CHECK(qvn_session_passport(session.get(), 0, &text) == QVN_STATUS_TUNER_GONE);
    CHECK(text == nullptr);

    // A platform that reads no passport.
    const auto without = new_state();
    {
        const std::scoped_lock lock(without->mutex);
        without->devices = {qvn::application::TunerDevice{"/dev/dvb/adapter0/frontend0", "", {"DVB-T"}, std::nullopt, std::nullopt}};
    }
    const auto unread = open_with(without, {});
    CHECK(qvn_session_passport(unread.get(), 0, &text) == QVN_STATUS_PASSPORT_UNAVAILABLE);
    CHECK(text == nullptr);
}

TEST_CASE("A scan of chosen carriers is checked before it starts, takes up to sixty-four of them and says what it was asked to visit", "[cabi][exports][scan]")
{
    const auto state = new_state();
    {
        const std::scoped_lock lock(state->mutex);
        state->lockable = {546'000'000};
        state->services = {qvn::application::ScannedService{1, 1, qvn::domain::ServiceId(3), std::nullopt, "Rete"}};
    }
    const auto session = open_handle(state);
    const auto status_of = [&] {
        qvn_scan_report* report = nullptr;
        qvn_scan_status status{};
        status.struct_size = sizeof status;
        REQUIRE(qvn_session_scan_status(session.get(), &report) == QVN_STATUS_OK);
        REQUIRE(qvn_scan_report_status(report, &status) == QVN_STATUS_OK);
        qvn_scan_report_destroy(report);
        return status;
    };
    const char* const one[] = {"546000000"};

    CHECK(qvn_session_start_scan_carriers(nullptr, one, 1) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_session_start_scan_carriers(session.get(), nullptr, 1) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_session_start_scan_carriers(session.get(), one, 0) == QVN_STATUS_INVALID_CARRIER);
    const std::vector<const char*> too_many(QVN_SCAN_MOST_CARRIERS + 1, "546000000");
    CHECK(qvn_session_start_scan_carriers(session.get(), too_many.data(), too_many.size()) == QVN_STATUS_INVALID_CARRIER);
    const char* const holed[] = {"546000000", nullptr};
    CHECK(qvn_session_start_scan_carriers(session.get(), holed, 2) == QVN_STATUS_INVALID_ARGUMENT);
    const char* const outside[] = {"546000000", "banana"};
    CHECK(qvn_session_start_scan_carriers(session.get(), outside, 2) == QVN_STATUS_INVALID_CARRIER);
    const char* const repeated[] = {"546000000", "t:546000000:8000000"};
    CHECK(qvn_session_start_scan_carriers(session.get(), repeated, 2) == QVN_STATUS_INVALID_CARRIER);
    CHECK(status_of().origin == QVN_SCAN_ORIGIN_NONE);

    REQUIRE(qvn_session_start_scan_carriers(session.get(), one, 1) == QVN_STATUS_OK);
    CHECK(status_of().origin == QVN_SCAN_ORIGIN_CHOSEN_CARRIERS);
    REQUIRE(until([&] { return status_of().running == 0; }));
    const auto finished = status_of();
    CHECK(finished.outcome == QVN_SCAN_COMPLETED);
    CHECK(finished.origin == QVN_SCAN_ORIGIN_CHOSEN_CARRIERS);
    CHECK(finished.services == 1);

    // The most carriers are taken, each of its own tuning.
    std::vector<std::string> texts;
    for (std::uint32_t at = 0; at < QVN_SCAN_MOST_CARRIERS; ++at) { texts.push_back(std::to_string(474'000'000U + at * 8'000'000U)); }
    std::vector<const char*> sixty_four;
    for (const auto& text : texts) { sixty_four.push_back(text.c_str()); }
    REQUIRE(qvn_session_start_scan_carriers(session.get(), sixty_four.data(), sixty_four.size()) == QVN_STATUS_OK);
    REQUIRE(qvn_session_stop_scan(session.get()) == QVN_STATUS_OK);
    REQUIRE(until([&] { return status_of().running == 0; }));
}

TEST_CASE("The index and the pages of a teletext channel are read through a session, and each refusal of the channel, the wait and the address has its status", "[cabi][exports][teletext]")
{
    const auto state = new_state();
    const auto session = open_with(state, {teletext_channel(21, 1, 0x120), channel_without_teletext(30, 9)});
    qvn_teletext_index* index = reinterpret_cast<qvn_teletext_index*>(1);
    qvn_teletext_page* page = reinterpret_cast<qvn_teletext_page*>(1);

    CHECK(qvn_session_teletext_index(nullptr, 21, 0, &index) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_session_teletext_index(session.get(), 21, 0, nullptr) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_session_teletext_index(session.get(), 99, 0, &index) == QVN_STATUS_UNKNOWN_CHANNEL);
    CHECK(index == nullptr);
    index = reinterpret_cast<qvn_teletext_index*>(1);
    CHECK(qvn_session_teletext_index(session.get(), 30, 0, &index) == QVN_STATUS_TELETEXT_ABSENT);
    CHECK(index == nullptr);
    CHECK(qvn_session_teletext_page(nullptr, 21, 0x110, 0, 0, 0, &page) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_session_teletext_page(session.get(), 21, 0x110, 0, 0, 0, nullptr) == QVN_STATUS_INVALID_ARGUMENT);
    for (const std::uint32_t address : {0x000U, 0x0FFU, 0x900U, 0xFFFFU}) {
        page = reinterpret_cast<qvn_teletext_page*>(1);
        CHECK(qvn_session_teletext_page(session.get(), 21, address, 0, 0, 0, &page) == QVN_STATUS_INVALID_ARGUMENT);
        CHECK(page == nullptr);
    }
    // None is a page, even one too wide to cut.
    for (const std::uint32_t subcode : {0x3F80U, 0x4000U, 0xFFFFU, 0x10000U, 0x13F7FU, 0xFFFFFFFFU}) {
        INFO("sub-code " << subcode);
        page = reinterpret_cast<qvn_teletext_page*>(1);
        CHECK(qvn_session_teletext_page(session.get(), 99, 0x110, 1, subcode, 0, &page) == QVN_STATUS_TELETEXT_PAGE_UNKNOWN);
        CHECK(page == nullptr);
    }
    CHECK(qvn_session_teletext_page(session.get(), 99, 0x110, 1, 0x3F7F, 0, &page) == QVN_STATUS_UNKNOWN_CHANNEL);
    CHECK(qvn_session_teletext_page(session.get(), 99, 0x110, 0, 0xFFFFFFFFU, 0, &page) == QVN_STATUS_UNKNOWN_CHANNEL);
    CHECK(qvn_session_teletext_page(session.get(), 99, 0x110, 0, 0, 0, &page) == QVN_STATUS_UNKNOWN_CHANNEL);
    CHECK(qvn_session_teletext_page(session.get(), 30, 0x110, 0, 0, 0, &page) == QVN_STATUS_TELETEXT_ABSENT);

    // The first request opens the teletext and finds it empty.
    REQUIRE(qvn_session_teletext_index(session.get(), 21, 0, &index) == QVN_STATUS_OK);
    CHECK(qvn_teletext_index_count(index) == 0);
    qvn_teletext_index_destroy(index);
    CHECK(qvn_session_teletext_page(session.get(), 21, 0x150, 0, 0, 0, &page) == QVN_STATUS_TELETEXT_PAGE_UNKNOWN);
    CHECK(page == nullptr);
    CHECK(qvn_session_teletext_page(session.get(), 21, 0x1FF, 0, 0, 0, &page) == QVN_STATUS_TELETEXT_PAGE_UNKNOWN);

    send(state, qvn::testing::service_stream(0x120));
    REQUIRE(qvn_session_teletext_index(session.get(), 21, 10'000, &index) == QVN_STATUS_OK);
    REQUIRE(qvn_teletext_index_count(index) >= 1);
    CHECK(qvn_teletext_index_sequence(index) >= 1);
    qvn_teletext_entry entry{};
    entry.struct_size = sizeof entry;
    REQUIRE(qvn_teletext_index_get(index, 0, &entry) == QVN_STATUS_OK);
    CHECK(entry.address == page_110);
    CHECK(entry.subcode_count == 1);
    qvn_teletext_index_destroy(index);

    REQUIRE(qvn_session_teletext_page(session.get(), 21, page_110, 0, 0, 10'000, &page) == QVN_STATUS_OK);
    qvn_teletext_info info{};
    info.struct_size = sizeof info;
    REQUIRE(qvn_teletext_page_info(page, &info) == QVN_STATUS_OK);
    CHECK(info.address == page_110);
    CHECK(info.subcode == 0);
    std::string row_one;
    for (std::uint32_t column = 0; column < QVN_TELETEXT_COLUMNS; ++column) {
        qvn_teletext_cell cell{};
        cell.struct_size = sizeof cell;
        REQUIRE(qvn_teletext_page_cell(page, 1, column, &cell) == QVN_STATUS_OK);
        row_one += static_cast<char>(cell.character < 0x80 ? cell.character : '?');
    }
    CHECK(row_one.contains("one"));
    qvn_teletext_page_destroy(page);
    qvn_teletext_page_destroy(nullptr);

    // A sent sub-code is found, another is not.
    REQUIRE(qvn_session_teletext_page(session.get(), 21, page_110, 1, 0, 0, &page) == QVN_STATUS_OK);
    qvn_teletext_page_destroy(page);
    CHECK(qvn_session_teletext_page(session.get(), 21, page_110, 1, 5, 0, &page) == QVN_STATUS_TELETEXT_PAGE_UNKNOWN);
    CHECK(page == nullptr);
}

TEST_CASE("Only as many channels are open for teletext as the session allows, and a channel with no teletext is told apart", "[cabi][exports][teletext]")
{
    const auto state = new_state();
    const auto session = open_with(state, {teletext_channel(21, 1, 0x120), teletext_channel(22, 2, 0x121), teletext_channel(23, 3, 0x122)});
    qvn_teletext_index* first = nullptr;
    qvn_teletext_index* second = nullptr;
    qvn_teletext_index* third = reinterpret_cast<qvn_teletext_index*>(1);

    REQUIRE(qvn_session_teletext_index(session.get(), 21, 0, &first) == QVN_STATUS_OK);
    REQUIRE(qvn_session_teletext_index(session.get(), 22, 0, &second) == QVN_STATUS_OK);
    CHECK(qvn_session_teletext_index(session.get(), 23, 0, &third) == QVN_STATUS_TELETEXT_SESSION_LIMIT);
    CHECK(third == nullptr);
    qvn_teletext_index_destroy(first);
    qvn_teletext_index_destroy(second);
    // A channel already open is served again.
    REQUIRE(qvn_session_teletext_index(session.get(), 21, 0, &first) == QVN_STATUS_OK);
    qvn_teletext_index_destroy(first);
}

TEST_CASE("A subscription to the pages of a channel hears each page stored, stops hearing when destroyed, and every refusal has its status", "[cabi][exports][teletext][events]")
{
    const auto state = new_state();
    const auto session = open_with(state, {teletext_channel(21, 1, 0x120), channel_without_teletext(30, 9)});
    Heard heard;
    Heard live;
    qvn_teletext_subscription* subscription = reinterpret_cast<qvn_teletext_subscription*>(1);

    CHECK(qvn_session_teletext_subscribe(nullptr, 21, QVN_TELETEXT_FEED_PAGES, 0, &Heard::keep, &heard, &subscription) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_session_teletext_subscribe(session.get(), 21, QVN_TELETEXT_FEED_PAGES, 0, nullptr, &heard, &subscription) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_session_teletext_subscribe(session.get(), 21, QVN_TELETEXT_FEED_PAGES, 0, &Heard::keep, &heard, nullptr) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_session_teletext_subscribe(session.get(), 21, 7, 0, &Heard::keep, &heard, &subscription) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(subscription == nullptr);
    for (const std::uint32_t address : {0x000U, 0x0FFU, 0x900U}) {
        subscription = reinterpret_cast<qvn_teletext_subscription*>(1);
        CHECK(qvn_session_teletext_subscribe(session.get(), 21, QVN_TELETEXT_FEED_CUES, address, &Heard::keep, &heard, &subscription) == QVN_STATUS_INVALID_ARGUMENT);
        CHECK(subscription == nullptr);
    }
    CHECK(qvn_session_teletext_subscribe(session.get(), 99, QVN_TELETEXT_FEED_PAGES, 0, &Heard::keep, &heard, &subscription) == QVN_STATUS_UNKNOWN_CHANNEL);
    CHECK(qvn_session_teletext_subscribe(session.get(), 30, QVN_TELETEXT_FEED_PAGES, 0, &Heard::keep, &heard, &subscription) == QVN_STATUS_TELETEXT_ABSENT);
    CHECK(subscription == nullptr);
    CHECK(heard.count() == 0);

    // The control proves later pages were published.
    const auto control = subscribe(session.get(), 21, QVN_TELETEXT_FEED_PAGES, 0, live);
    {
        const auto first = subscribe(session.get(), 21, QVN_TELETEXT_FEED_PAGES, 0, heard);
        send(state, qvn::testing::service_stream(0x120));
        REQUIRE(heard.wait_for([](const Heard::Event& event) { return event.kind == QVN_TELETEXT_EVENT_PAGE_STORED && event.address == page_110; }));
        const std::scoped_lock lock(heard.mutex);
        for (const auto& event : heard.events) {
            CHECK(event.struct_size == sizeof(qvn_teletext_event));
            CHECK(event.lines.empty());
        }
        for (std::size_t at = 1; at < heard.events.size(); ++at) { CHECK(heard.events[at].event_sequence > heard.events[at - 1].event_sequence); }
    }
    // A destroyed subscription hears nothing more.
    REQUIRE(live.wait_for([](const Heard::Event& event) { return event.kind == QVN_TELETEXT_EVENT_PAGE_STORED; }));
    const auto kept = heard.count();
    const auto live_before = live.count();
    send(state, qvn::testing::service_stream(0x120));
    REQUIRE(until([&] { return live.count() > live_before; }));
    CHECK(heard.count() == kept);
    qvn_teletext_subscription_destroy(nullptr);
}

TEST_CASE("A subscription to the subtitles of a page hears the cue, and the end of the session is its last event, told once", "[cabi][exports][teletext][events]")
{
    const auto state = new_state();
    auto session = open_with(state, {teletext_channel(22, 2, 0x130)});
    Heard heard;
    const auto subscription = subscribe(session.get(), 22, QVN_TELETEXT_FEED_CUES, QVN_TELETEXT_ADDRESS(8, 0x88), heard);

    auto packets = qvn::testing::subtitle_stream(0x130);
    const auto clearing = next_header(0x130, 8, 0x90, 2);
    packets.insert(packets.end(), clearing.begin(), clearing.end());
    send(state, packets);
    REQUIRE(heard.wait_for([](const Heard::Event& event) { return event.kind == QVN_TELETEXT_EVENT_CUE; }));
    {
        const std::scoped_lock lock(heard.mutex);
        for (const auto& event : heard.events) {
            if (event.kind != QVN_TELETEXT_EVENT_CUE) { continue; }
            REQUIRE(event.lines.size() == 1);
            CHECK(event.lines.front() == "Hi");
            CHECK(event.start_ticks == 90'000);
            CHECK(event.duration_ticks == 180'000);
        }
    }

    session.reset();
    REQUIRE(heard.wait_for([](const Heard::Event& event) { return event.kind == QVN_TELETEXT_EVENT_ENDED; }));
    const std::scoped_lock lock(heard.mutex);
    CHECK(heard.events.back().kind == QVN_TELETEXT_EVENT_ENDED);
    CHECK(heard.events.back().end_reason == QVN_TELETEXT_END_STOPPED);
    std::size_t ended = 0;
    for (const auto& event : heard.events) { ended += event.kind == QVN_TELETEXT_EVENT_ENDED ? 1U : 0U; }
    CHECK(ended == 1);
}

TEST_CASE("A session serves eight subscriptions to the teletext at once and refuses the ninth as busy", "[cabi][exports][teletext][events]")
{
    const auto state = new_state();
    const auto session = open_with(state, {teletext_channel(21, 1, 0x120)});
    Heard heard;
    std::vector<SubscriptionHandle> held;
    for (int at = 0; at < 8; ++at) { held.push_back(subscribe(session.get(), 21, QVN_TELETEXT_FEED_PAGES, 0, heard)); }

    qvn_teletext_subscription* ninth = reinterpret_cast<qvn_teletext_subscription*>(1);
    CHECK(qvn_session_teletext_subscribe(session.get(), 21, QVN_TELETEXT_FEED_PAGES, 0, &Heard::keep, &heard, &ninth) == QVN_STATUS_TELETEXT_BUSY);
    CHECK(ninth == nullptr);

    held.pop_back();
    REQUIRE(qvn_session_teletext_subscribe(session.get(), 21, QVN_TELETEXT_FEED_PAGES, 0, &Heard::keep, &heard, &ninth) == QVN_STATUS_OK);
    qvn_teletext_subscription_destroy(ninth);
}
