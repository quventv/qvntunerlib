#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "../application/synthetic_service.hpp"
#include "../support/discard.hpp"
#include "../support/eventually.hpp"
#include "../support/logo_images.hpp"
#include "../support/manual_steady_clock.hpp"
#include "../support/present.hpp"
#include "application/logo_archive.hpp"
#include "application/scan_job.hpp"
#include "application/tuned_channel_streams.hpp"
#include "fake_backend.hpp"
#include "precondition_trap.hpp"
#include "qvntuner/session.hpp"
#include "session/not_null.hpp"
#include "session/session_access.hpp"

using namespace std::chrono_literals;
using qvntuner::Error;
using qvntuner::LineupOrigin;
using qvntuner::Session;

namespace {

using namespace qvn;

/// @brief Makes the state of a fake backend.
/// @return The state.
std::shared_ptr<testing::FakeBackendState> new_state()
{
    return std::make_shared<testing::FakeBackendState>();
}

/// @brief Makes a channel on a terrestrial carrier.
/// @param number The assigned number.
/// @param service The service identifier.
/// @param hertz The frequency of the carrier.
/// @return The channel.
application::Channel restored_channel(std::uint32_t number, std::uint16_t service, std::uint64_t hertz)
{
    return application::Channel{application::NumberedService{application::ScannedService{1, 1, domain::ServiceId(service), std::nullopt, "Rete"}, number},
        std::make_shared<domain::TerrestrialMultiplex>(*domain::Frequency::from_hertz(hertz), 8'000'000, std::nullopt)};
}

/// @brief Makes three restored channels, out of order.
/// @return The channels.
std::vector<application::Channel> three_channels()
{
    return {restored_channel(12, 2, 546'000'000), restored_channel(3, 1, 546'000'000), restored_channel(40, 3, 682'000'000)};
}

/// @brief Opens a session over a fake backend and fails the case when it is refused.
/// @param state The state of the backend.
/// @param restored The channels restored.
/// @param tuners The number of tuners.
/// @param options The options.
/// @param clock The clock of the session.
/// @return The session.
Session make_session(const std::shared_ptr<testing::FakeBackendState>& state, std::vector<application::Channel> restored = {}, std::size_t tuners = 1,
    const qvntuner::Options& options = {}, std::shared_ptr<const application::SteadyClock> clock = std::make_shared<const application::SystemSteadyClock>())
{
    auto session = qvntuner::SessionAccess().assemble(
        testing::dependencies_for(state, std::move(restored), tuners, "one terrestrial 546000000/8000000*1\n", std::move(clock)), options);
    REQUIRE(session);
    return std::move(*session);
}

/// @brief Tells whether two line-ups hold the same channels in the same order.
/// @param left One line-up.
/// @param right The other.
/// @return `true` when they do; otherwise `false`.
bool same_line_up(const std::vector<qvntuner::Channel>& left, const std::vector<qvntuner::Channel>& right)
{
    return std::ranges::equal(left, right, [](const qvntuner::Channel& one, const qvntuner::Channel& other) {
        return one.number == other.number && one.name == other.name && one.original_network == other.original_network &&
            one.transport_stream == other.transport_stream && one.service == other.service && one.frequency_hz == other.frequency_hz;
    });
}

/// @brief Makes the backend lock one carrier and find one service.
/// @param state The state of the backend.
void give_one_service(const std::shared_ptr<testing::FakeBackendState>& state)
{
    const std::scoped_lock lock(state->mutex);
    state->lockable = {546'000'000};
    state->services = {application::ScannedService{1, 1, domain::ServiceId(0x10), std::nullopt, "Prova"}};
}

/// @brief The instant the guide cases are placed around.
constexpr std::chrono::sys_seconds noon = std::chrono::sys_days(std::chrono::year(2026) / 12 / 10) + 12h;

/// @brief Reads the same instant every time.
class FixedWall final : public application::WallClock {
public:
    /// @inheritdoc
    [[nodiscard]] std::chrono::sys_seconds now() const override { return noon; }
};

/// @brief Fails when it is read, as a clock that could not be read would.
class FailingWall final : public application::WallClock {
public:
    /// @inheritdoc
    [[nodiscard]] std::chrono::sys_seconds now() const override { throw std::runtime_error("clock"); }
};

/// @brief Makes a clock that reads the same instant every time.
/// @return The clock.
std::shared_ptr<const application::WallClock> fixed_wall()
{
    return std::make_shared<const FixedWall>();
}

/// @brief Makes a guide event around noon.
/// @param service The service identifier.
/// @param id The event identifier.
/// @param from_noon How long after noon it starts.
/// @param lasts How long it lasts.
/// @param title The title.
/// @return The event.
application::GuideEvent aired(std::uint16_t service, std::uint16_t id, std::chrono::seconds from_noon, std::chrono::seconds lasts, std::string title)
{
    return application::GuideEvent{1, 1, domain::ServiceId(service), id, noon + from_noon, lasts, std::move(title), "short", {}};
}

/// @brief A snapshot that knows its generation only once it has been loaded, as a file does.
class GenerationAfterLoad final : public qvn::application::LineupPersistence {
public:
    /// @inheritdoc
    std::vector<qvn::application::Channel> load() noexcept override
    {
        generation_ = 7;
        return {restored_channel(5, 1, 546'000'000)};
    }
    /// @inheritdoc
    std::expected<void, std::string_view> save(std::span<const qvn::application::Channel>) noexcept override { return {}; }
    /// @inheritdoc
    [[nodiscard]] std::uint64_t generation() const noexcept override { return generation_; }
    /// @inheritdoc
    std::expected<std::uint64_t, qvn::application::ScanGenerationError> begin_scan(std::span<const qvn::application::Channel>) noexcept override
    {
        return ++generation_;
    }

private:
    /// @brief The generation, known once the snapshot is loaded.
    std::uint64_t generation_ = 0;
};

/// @brief Makes a PNG image.
/// @param size The size in bytes.
/// @return The bytes.
std::vector<std::uint8_t> logo_png(std::size_t size = 24) { return qvn::testing::logo_image<std::uint8_t>(qvn::testing::LogoImage::png, size, 0x11); }

/// @brief Keeps the images in memory and counts the reads that ask for one.
class CountingStorage final : public application::LogoStorage {
public:
    /// @inheritdoc
    std::expected<std::vector<application::LogoEntry>, application::LogoError> list() const override { return inner.list(); }
    /// @inheritdoc
    std::expected<std::vector<std::byte>, application::LogoError> read(const domain::ServiceIdentity& service, application::LogoKind kind) const override
    {
        ++reads;
        return inner.read(service, kind);
    }
    /// @inheritdoc
    std::expected<void, application::LogoError> write(const domain::ServiceIdentity& service, application::LogoKind kind, std::span<const std::byte> image) override
    {
        return inner.write(service, kind, image);
    }
    /// @inheritdoc
    std::expected<void, application::LogoError> remove(const domain::ServiceIdentity& service) override { return inner.remove(service); }

    /// @brief The images.
    application::MemoryLogoStorage inner;
    /// @brief How many reads asked for an image.
    mutable std::atomic<int> reads{0};
};

/// @brief Makes a service of five components, one of them a sound.
/// @param audio_pid The packet identifier of the sound.
/// @param audio_language The language of the sound.
/// @return The source.
qvn::testing::synthetic::Source service_with(std::uint16_t audio_pid, const std::string& audio_language)
{
    qvn::testing::synthetic::Source source;
    source.clock = 0x100;
    source.components = {{0x100, "video", ""}, {audio_pid, "audio", audio_language}, {0x102, "subtitle", "eng"}, {0x103, "teletext", "deu"}, {0x104, "data", ""}};
    return source;
}

} // namespace

TEST_CASE("A session is refused for an option out of range or a plan the table lacks", "[session][facade]")
{
    const auto state = new_state();
    qvntuner::Options slow;
    slow.lock_wait = 61s;
    qvntuner::Options none;
    none.lock_wait = 0ms;
    qvntuner::Options unknown;
    unknown.plan = "mars";

    CHECK(qvntuner::SessionAccess().assemble(testing::dependencies_for(state), slow).error() == Error::invalid_option);
    CHECK(qvntuner::SessionAccess().assemble(testing::dependencies_for(state), none).error() == Error::invalid_option);
    CHECK(qvntuner::SessionAccess().assemble(testing::dependencies_for(state), unknown).error() == Error::unknown_plan);
    CHECK(qvntuner::SessionAccess().assemble(testing::dependencies_for(state, {}, 0), {}).error() == Error::backend_unavailable);
}

TEST_CASE("A lock wait of one millisecond and one of sixty seconds are accepted", "[session][facade]")
{
    const auto state = new_state();
    qvntuner::Options shortest;
    shortest.lock_wait = 1ms;
    qvntuner::Options longest;
    longest.lock_wait = 60'000ms;

    CHECK(qvntuner::SessionAccess().assemble(testing::dependencies_for(state), shortest));
    CHECK(qvntuner::SessionAccess().assemble(testing::dependencies_for(state), longest));
}

TEST_CASE("The plans of the table are listed in its order, and the session asks the first when none is named", "[session][facade]")
{
    const auto state = new_state();
    auto two = testing::dependencies_for(state, {}, 1, "first terrestrial 546000000/8000000*1\nsecond terrestrial 682000000/8000000*1\n");
    const auto session = qvntuner::SessionAccess().assemble(std::move(two), {});
    REQUIRE(session);
    CHECK(session->plans() == std::vector<std::string>{"first", "second"});
}

TEST_CASE("A restored line-up is listed in the order of its numbers with the identity and carrier of each channel", "[session][facade]")
{
    const auto state = new_state();
    const auto session = make_session(state, three_channels());

    const auto channels = session.channels();

    REQUIRE(channels.size() == 3);
    CHECK(channels[0].number == 3);
    CHECK(channels[1].number == 12);
    CHECK(channels[2].number == 40);
    CHECK(channels[2].frequency_hz == 682'000'000);
    CHECK(session.lineup_origin() == qvntuner::LineupOrigin::restored);
    REQUIRE(session.guide_xmltv());
    CHECK(session.guide_xmltv()->find("<tv") != std::string::npos);
}

TEST_CASE("A session with nothing restored has an empty line-up, no reading and a device list", "[session][facade]")
{
    const auto state = new_state();
    state->devices = {application::TunerDevice{"Tuner", "usb", {"DVB-T"}, std::nullopt, std::nullopt}};
    const auto session = make_session(state, {}, 2);

    CHECK(session.channels().empty());
    CHECK(session.lineup_origin() == qvntuner::LineupOrigin::empty);
    const auto readings = session.signal();
    REQUIRE(readings.size() == 2);
    CHECK_FALSE(readings[0]);
    CHECK_FALSE(readings[1]);
    const auto devices = session.devices();
    REQUIRE(devices);
    REQUIRE(devices->size() == 1);
    CHECK((*devices)[0].name == "Tuner");
    CHECK((*devices)[0].systems == std::vector<std::string>{"DVB-T"});
    CHECK_FALSE(session.scan_status().running);
}

TEST_CASE("A failed or throwing inventory is a tuner error, never an empty list", "[session][facade]")
{
    const auto state = new_state();
    const auto session = make_session(state);

    {
        const std::scoped_lock lock(state->mutex);
        state->inventory_failure = application::TunerError::busy;
    }
    CHECK(session.devices().error() == Error::tuner_busy);
    {
        const std::scoped_lock lock(state->mutex);
        state->inventory_failure.reset();
        state->inventory_throws = true;
    }
    CHECK(session.devices().error() == Error::tuner_failed);
}

TEST_CASE("A scan of a named plan fills the line-up and says how it ended", "[session][facade][scan]")
{
    const auto state = new_state();
    {
        const std::scoped_lock lock(state->mutex);
        state->lockable = {546'000'000};
        state->services = {application::ScannedService{1, 1, domain::ServiceId(0x10), std::nullopt, "Prova"}};
    }
    auto session = make_session(state);

    REQUIRE(session.start_scan("one"));
    REQUIRE(qvn::testing::eventually([&] { return session.scan_status().outcome != qvntuner::ScanOutcome::none; }));

    const auto status = session.scan_status();
    CHECK(status.outcome == qvntuner::ScanOutcome::completed);
    CHECK(status.generation == 1);
    CHECK(status.services == 1);
    REQUIRE(session.channels().size() == 1);
    CHECK(session.channels()[0].name == "Prova");
    CHECK(session.channels()[0].frequency_hz == 546'000'000);
    CHECK(session.lineup_origin() == qvntuner::LineupOrigin::scanned);
}

TEST_CASE("A scan is refused for a plan the table lacks and leaves the generation where it was", "[session][facade][scan]")
{
    const auto state = new_state();
    auto session = make_session(state);

    const auto started = session.start_scan("mars");

    REQUIRE_FALSE(started);
    CHECK(started.error() == Error::unknown_plan);
    CHECK(session.scan_status().generation == 0);
    session.stop_scan();
}

TEST_CASE("A channel that is not in the line-up is not opened", "[session][facade][stream]")
{
    const auto state = new_state();
    auto session = make_session(state, three_channels());

    const auto opened = session.open_channel(99);

    REQUIRE_FALSE(opened);
    CHECK(opened.error() == Error::unknown_channel);
}

TEST_CASE("A viewer reads the bytes of its channel and the tuner is free again once it leaves", "[session][facade][stream]")
{
    const auto state = new_state();
    auto session = make_session(state, three_channels());
    {
        auto stream = session.open_channel(3);
        REQUIRE(stream);
        REQUIRE(qvn::testing::eventually([&] { return state->publishing.load() != nullptr; }));
        const std::vector<std::uint8_t> bytes{1, 2, 3};
        state->publishing.load()->publish(bytes);

        const auto read = stream->read(1s);

        REQUIRE(read);
        CHECK(*read == bytes);
        const auto idle = stream->read(1ms);
        REQUIRE_FALSE(idle);
        CHECK(idle.error() == qvntuner::StreamEnd::idle);
    }
    CHECK(state->publishing.load() == nullptr);
    CHECK(session.open_channel(3));
}

TEST_CASE("A stream that outlives its session ends and can still be read and destroyed", "[session][facade][stream]")
{
    const auto state = new_state();
    auto session = std::make_unique<Session>(make_session(state, three_channels()));
    auto stream = session->open_channel(3);
    REQUIRE(stream);

    session.reset();

    const auto read = stream->read(10ms);
    REQUIRE_FALSE(read);
    CHECK(read.error() == qvntuner::StreamEnd::source_ended);
    CHECK(state->publishing.load() == nullptr);
}

TEST_CASE("A stream is ended for good by the end of its source", "[session][facade][stream]")
{
    const auto state = new_state();
    auto session = make_session(state, three_channels());
    auto stream = session.open_channel(3);
    REQUIRE(stream);
    REQUIRE(qvn::testing::eventually([&] { return state->publishing.load() != nullptr; }));

    state->publishing.load()->close();

    const auto read = stream->read(1s);
    REQUIRE_FALSE(read);
    CHECK(read.error() == qvntuner::StreamEnd::source_ended);
}

TEST_CASE("A stream moved over another gives back the tuner of the one it replaces and keeps its own", "[session][facade][stream]")
{
    const auto state = new_state();
    auto session = make_session(state,
        {restored_channel(12, 2, 546'000'000), restored_channel(40, 3, 682'000'000), restored_channel(50, 4, 722'000'000)}, 2);
    auto first = session.open_channel(12);
    auto second = session.open_channel(40);
    REQUIRE(first);
    REQUIRE(second);
    REQUIRE(session.open_channel(50).error() == Error::tuner_busy);

    *first = std::move(*second);

    CHECK(session.open_channel(50));
    CHECK(session.open_channel(40));
}

TEST_CASE("A recording is held, opened, released twice without a fault, and then gone", "[session][facade][recording]")
{
    const auto state = new_state();
    auto session = make_session(state, three_channels());

    auto lease = session.take_recording(12);
    REQUIRE(lease);
    CHECK(lease->channel() == 12);
    CHECK_FALSE(lease->id().empty());
    CHECK(session.take_recording(99).error() == Error::unknown_channel);
    {
        const auto stream = session.open_recording(*lease);
        CHECK(stream);
    }

    CHECK(lease->release());
    CHECK(lease->release());
    CHECK(session.open_recording(*lease).error() == Error::lease_unknown);
}

TEST_CASE("A recording lease gives its tuner back when it is destroyed or moved over", "[session][facade][recording]")
{
    const auto state = new_state();
    auto session = make_session(state,
        {restored_channel(12, 2, 546'000'000), restored_channel(40, 3, 682'000'000), restored_channel(50, 4, 722'000'000)}, 2);
    {
        auto first = session.take_recording(12);
        auto second = session.take_recording(40);
        REQUIRE(first);
        REQUIRE(second);
        CHECK(session.take_recording(50).error() == Error::tuner_busy);

        *first = std::move(*second);

        CHECK(first->channel() == 40);
        auto third = session.take_recording(50);
        CHECK(third);
    }
    // Both tuners are free again.
    auto again = session.take_recording(12);
    auto other = session.take_recording(50);
    CHECK(again);
    CHECK(other);
}

TEST_CASE("A recording lease that outlives its session is void and still releases and dies safely", "[session][facade][recording]")
{
    const auto state = new_state();
    auto session = std::make_unique<Session>(make_session(state, three_channels()));
    auto lease = session->take_recording(12);
    REQUIRE(lease);

    session.reset();

    CHECK(lease->release());
    CHECK(lease->channel() == 12);
}

TEST_CASE("A recording takes the only tuner from a viewer, which is then told its source ended", "[session][facade][recording]")
{
    const auto state = new_state();
    auto session = make_session(state, three_channels());
    auto viewer = session.open_channel(3);
    REQUIRE(viewer);

    const auto lease = session.take_recording(40);

    REQUIRE(lease);
    const auto read = viewer->read(1s);
    REQUIRE_FALSE(read);
    CHECK(read.error() == qvntuner::StreamEnd::source_ended);
}

TEST_CASE("The roles of a session are lent while it lives and follow it when it is moved", "[session][facade][access]")
{
    const auto state = new_state();
    auto session = make_session(state, three_channels());
    const auto held = qvntuner::SessionAccess().hold(session);
    REQUIRE(held);
    const auto* before = testing::present(held).roles;
    CHECK(before->lineup.snapshot().size() == 3);

    auto moved = std::move(session);

    CHECK(testing::present(qvntuner::SessionAccess().hold(moved)).roles == before);
    // NOLINTNEXTLINE(bugprone-use-after-move) Justification: the case reads a moved-from object.
    CHECK_FALSE(qvntuner::SessionAccess().hold(session).has_value());
    CHECK(before->backend.tuners() == 1);
}

TEST_CASE("A passport is read for a listed device, and refused for an unlisted one or where there is no probe", "[session][facade][passport]")
{
    const auto state = new_state();
    state->devices = {application::TunerDevice{"Tuner", "usb", {"DVB-T"}, std::uint16_t{0x2040}, std::nullopt}};

    const auto without_probe = make_session(state);
    CHECK(without_probe.passport(0).error() == Error::passport_unavailable);
    CHECK(without_probe.passport(1).error() == Error::unknown_device);

    auto dependencies = testing::dependencies_for(state);
    dependencies.probe = std::make_unique<testing::EchoProbe>();
    auto probed = qvntuner::SessionAccess().assemble(std::move(dependencies), {});
    REQUIRE(probed);
    const auto passport = probed->passport(0);
    REQUIRE(passport);
    CHECK(passport->model == "Tuner");
    CHECK(passport->vendor_id == std::optional<std::uint16_t>(0x2040));
    CHECK(passport->ordinal == 0);
    CHECK(probed->passport(4).error() == Error::unknown_device);

    {
        const std::scoped_lock lock(state->mutex);
        state->inventory_failure = application::TunerError::gone;
    }
    CHECK(probed->passport(0).error() == Error::tuner_gone);
}

TEST_CASE("A backend that throws when the session is made is a backend that is not available", "[session][facade][faults]")
{
    for (const auto fault : {testing::Fault::runtime, testing::Fault::invalid}) {
        const auto state = new_state();
        state->reception_fault = fault;
        CHECK(qvntuner::SessionAccess().assemble(testing::dependencies_for(state), {}).error() == Error::backend_unavailable);
        state->reception_fault = testing::Fault::none;
        state->tuners_fault = fault;
        CHECK(qvntuner::SessionAccess().assemble(testing::dependencies_for(state, {}, 1), {}).error() == Error::backend_unavailable);
    }
}

TEST_CASE("A reception that throws while a channel opens is a tuner failure that leaves the tuner free", "[session][facade][faults]")
{
    const auto fault = GENERATE(testing::Fault::runtime, testing::Fault::invalid);
    const auto state = new_state();
    auto session = make_session(state, three_channels());

    for (auto* where : {&state->stream_fault, &state->start_fault, &state->filter_fault}) {
        where->store(fault);
        const auto opened = session.open_channel(3);
        REQUIRE_FALSE(opened);
        CHECK(opened.error() == Error::tuner_failed);
        where->store(testing::Fault::none);
        // The refusal gave the tuner back: the next channel opens.
        CHECK(session.open_channel(3));
    }
}

TEST_CASE("A source of identifiers that throws makes a recording fail without holding a tuner", "[session][facade][faults]")
{
    const auto fault = GENERATE(testing::Fault::runtime, testing::Fault::invalid);
    const auto state = new_state();
    auto session = make_session(state, three_channels());
    state->ids_fault = fault;

    const auto lease = session.take_recording(12);

    REQUIRE_FALSE(lease);
    CHECK(lease.error() == Error::tuner_failed);
    state->ids_fault = testing::Fault::none;
    CHECK(session.take_recording(12));
}

TEST_CASE("A reception that throws while a recording opens is a tuner failure", "[session][facade][faults]")
{
    const auto fault = GENERATE(testing::Fault::runtime, testing::Fault::invalid);
    const auto state = new_state();
    auto session = make_session(state, three_channels());
    auto lease = session.take_recording(12);
    REQUIRE(lease);
    state->stream_fault = fault;

    const auto opened = session.open_recording(*lease);

    REQUIRE_FALSE(opened);
    CHECK(opened.error() == Error::tuner_failed);
    CHECK(lease->release());
}

TEST_CASE("A filter that throws while a stream is read ends the stream and does not reach the reader", "[session][facade][faults]")
{
    const auto fault = GENERATE(testing::Fault::runtime, testing::Fault::invalid);
    const auto state = new_state();
    auto session = make_session(state, three_channels());
    auto stream = session.open_channel(3);
    REQUIRE(stream);
    REQUIRE(qvn::testing::eventually([&] { return state->publishing.load() != nullptr; }));
    state->filter_run_fault = fault;
    state->publishing.load()->publish(std::vector<std::uint8_t>{1, 2, 3});

    const auto first = stream->read(1s);
    const auto second = stream->read(1s);

    REQUIRE_FALSE(first);
    CHECK(first.error() == qvntuner::StreamEnd::source_ended);
    REQUIRE_FALSE(second);
    CHECK(second.error() == qvntuner::StreamEnd::source_ended);
}

TEST_CASE("Destroying a session does not wait for the long read of a viewer", "[session][facade][stream]")
{
    const auto state = new_state();
    auto session = std::make_unique<Session>(make_session(state, three_channels()));
    auto stream = session->open_channel(3);
    REQUIRE(stream);
    std::atomic<bool> reading{false};
    std::expected<std::vector<std::uint8_t>, qvntuner::StreamEnd> result;
    std::jthread reader([&] {
        reading = true;
        result = stream->read(30s);
    });
    REQUIRE(qvn::testing::eventually([&] { return reading.load(); }));

    session.reset();
    reader.join();

    // A read left to run out reads idle instead.
    REQUIRE_FALSE(result);
    CHECK(result.error() == qvntuner::StreamEnd::source_ended);
}

TEST_CASE("Destroying a session does not wait for the pause of a scan whose tuner is held by another program", "[session][facade][scan]")
{
    const auto state = new_state();
    state->tune_busy = true;
    const auto clock = std::make_shared<testing::ManualSteadyClock>();
    auto session = std::make_unique<Session>(make_session(state, {}, 1, {}, clock));
    REQUIRE(session->start_scan("one"));
    // The scan pauses once the clock counts one.
    REQUIRE(clock->until_paused(1, 10s));

    session.reset();

    SUCCEED("The pause ends only at a stop: the clock never moves.");
}

TEST_CASE("Stopping a scan that waits for a busy tuner ends it without the whole pause", "[session][facade][scan]")
{
    const auto state = new_state();
    state->tune_busy = true;
    const auto clock = std::make_shared<testing::ManualSteadyClock>();
    auto session = make_session(state, {}, 1, {}, clock);
    REQUIRE(session.start_scan("one"));
    REQUIRE(clock->until_paused(1, 10s));

    session.stop_scan();

    CHECK(qvn::testing::eventually([&] { return !session.scan_status().running; }));
}

TEST_CASE("Many threads using one session at once break nothing, and every line-up they read is a whole one", "[session][facade][threads]")
{
    const auto restored = make_session(new_state(), three_channels()).channels();
    const auto scan_state = new_state();
    give_one_service(scan_state);
    auto scanner = make_session(scan_state, {}, 2);
    REQUIRE(scanner.start_scan("one"));
    REQUIRE(qvn::testing::eventually([&] { return !scanner.scan_status().running; }));
    const auto scanned = scanner.channels();
    REQUIRE(scanned.size() == 1);

    const auto state = new_state();
    give_one_service(state);
    auto session = make_session(state, three_channels(), 2);
    std::atomic<unsigned> reads{0};
    std::atomic<unsigned> mixed{0};
    std::atomic<unsigned> strange_origin{0};
    {
        std::vector<std::jthread> workers;
        workers.reserve(6);
        for (int worker = 0; worker < 6; ++worker) {
            workers.emplace_back([&, worker] {
                for (int round = 0; round < 200; ++round) {
                    switch ((worker + round) % 6) {
                    case 0: {
                        const auto seen = session.channels();
                        ++reads;
                        if (!same_line_up(seen, restored) && !same_line_up(seen, scanned)) { ++mixed; }
                        const auto origin = session.lineup_origin();
                        if (origin != LineupOrigin::restored && origin != LineupOrigin::scanned) { ++strange_origin; }
                        break;
                    }
                    case 1: static_cast<void>(session.scan_status()); static_cast<void>(session.plans()); break;
                    case 2: testing::discard(session.start_scan("one")); session.stop_scan(); break;
                    case 3: if (auto stream = session.open_channel(3)) { testing::discard(stream->read(0ms)); } break;
                    case 4: if (auto lease = session.take_recording(40)) { testing::discard(lease->release()); } break;
                    default: testing::discard(session.signal()); testing::discard(session.guide_xmltv()); testing::discard(session.devices()); break;
                    }
                }
            });
        }
    }

    CHECK(reads > 0);
    CHECK(mixed == 0);
    CHECK(strange_origin == 0);
    session.stop_scan();
    REQUIRE(qvn::testing::eventually([&] { return !session.scan_status().running; }));
    const auto last = session.channels();
    if (session.lineup_origin() == LineupOrigin::scanned) {
        CHECK(same_line_up(last, scanned));
    } else {
        CHECK(session.lineup_origin() == LineupOrigin::restored);
        CHECK(same_line_up(last, restored));
    }

    REQUIRE(session.start_scan("one"));
    REQUIRE(qvn::testing::eventually([&] { return !session.scan_status().running; }));
    CHECK(session.scan_status().outcome == qvntuner::ScanOutcome::completed);
    CHECK(session.lineup_origin() == LineupOrigin::scanned);
    CHECK(same_line_up(session.channels(), scanned));
}

TEST_CASE("A session writes its opening and its closing at info level and a scan request at debug level", "[session][facade][diagnostics]")
{
    using qvn::application::DiagnosticLevel;
    const auto state = new_state();
    {
        auto session = make_session(state, three_channels());
        CHECK(state->diagnostics->count(DiagnosticLevel::info, "session.opened") == 1);
        CHECK(state->diagnostics->count(DiagnosticLevel::info, "session.closing") == 0);
        testing::discard(session.start_scan());
        testing::discard(session.start_scan("one"));
        CHECK(state->diagnostics->count(DiagnosticLevel::debug, "session.scan") == 2);
    }

    CHECK(state->diagnostics->count(DiagnosticLevel::info, "session.closing") == 1);
    CHECK(state->diagnostics->count(DiagnosticLevel::error) == 0);
}

TEST_CASE("A fault inside the session is written once as an error line with its site", "[session][facade][diagnostics]")
{
    using qvn::application::DiagnosticLevel;
    const auto state = new_state();
    auto session = make_session(state, three_channels());
    state->stream_fault = testing::Fault::runtime;

    CHECK_FALSE(session.open_channel(3));

    CHECK(state->diagnostics->count(DiagnosticLevel::error, "session.fault") == 1);
}

TEST_CASE("The guide on the air is told for each channel in the order of the line-up, with what follows", "[session][facade][guide]")
{
    const auto state = new_state();
    state->wall = fixed_wall();
    const auto session = make_session(state, three_channels());
    auto on_air = aired(1, 10, -10min, 60min, "On");
    on_air.details.content = {{4, 1, 0}, {1, 0, 0}, {4, 2, 0}, {11, 0, 0}};
    on_air.details.ratings = {{domain::CountryCode::from("ITA").value(), 5}, {domain::CountryCode::from("DEU").value(), 0}};
    on_air.details.extended_description = "long";
    REQUIRE(state->events.load() != nullptr);
    auto& store = *state->events.load();
    REQUIRE(store.put(on_air, noon) == application::GuidePutResult::stored);
    REQUIRE(store.put(aired(1, 11, 50min, 30min, "Next"), noon) == application::GuidePutResult::stored);
    REQUIRE(store.put(aired(2, 20, 120min, 30min, "Later"), noon) == application::GuidePutResult::stored);

    const auto guide = session.guide_now();

    REQUIRE(guide);
    REQUIRE(guide->size() == 3);
    CHECK((*guide)[0].number == 3);
    const auto& on = testing::present((*guide)[0].now);
    CHECK(on.title == "On");
    CHECK(on.description == "short");
    CHECK(on.extended_description == "long");
    CHECK(on.start == noon - 10min);
    CHECK(on.stop == noon + 50min);
    CHECK(on.genres == std::vector<std::string>{"Sports", "Movie/Drama"});
    REQUIRE(on.ratings.size() == 1);
    CHECK(on.ratings[0].country == "ITA");
    CHECK(on.ratings[0].age == 8);
    CHECK(testing::present((*guide)[0].next).title == "Next");
    CHECK((*guide)[1].number == 12);
    CHECK_FALSE((*guide)[1].now);
    CHECK(testing::present((*guide)[1].next).title == "Later");
    CHECK((*guide)[2].number == 40);
    CHECK_FALSE((*guide)[2].now);
    CHECK_FALSE((*guide)[2].next);
}

TEST_CASE("An empty line-up and a channel without an event are an answer, not a failure", "[session][facade][guide]")
{
    const auto state = new_state();
    state->wall = fixed_wall();
    const auto empty = make_session(state);

    const auto none = empty.guide_now();

    REQUIRE(none);
    CHECK(none->empty());
    const auto bare_state = new_state();
    bare_state->wall = fixed_wall();
    const auto session = make_session(bare_state, three_channels());
    const auto without = session.guide_now();
    REQUIRE(without);
    REQUIRE(without->size() == 3);
    for (const auto& entry : *without) {
        CHECK_FALSE(entry.now);
        CHECK_FALSE(entry.next);
    }
}

TEST_CASE("A fault while the guide is read is an error and not an empty guide", "[session][facade][guide]")
{
    using qvn::application::DiagnosticLevel;
    const auto state = new_state();
    state->wall = std::make_shared<const FailingWall>();
    const auto session = make_session(state, three_channels());

    const auto guide = session.guide_now();

    REQUIRE_FALSE(guide);
    CHECK(guide.error() == Error::tuner_failed);
    CHECK(state->diagnostics->count(DiagnosticLevel::error, "session.fault") == 1);
}

TEST_CASE("The clock comparison is nothing until a time table is read, then how far the machine stands from it", "[session][facade][guide]")
{
    const auto state = new_state();
    state->wall = fixed_wall();
    const auto session = make_session(state, three_channels());
    CHECK_FALSE(session.clock_check());
    REQUIRE(state->time.load() != nullptr);

    state->time.load()->observe(noon + 90s);
    const auto near = session.clock_check();
    state->time.load()->observe(noon + 3h);
    const auto far = session.clock_check();

    CHECK(testing::present(near).skew == 90s);
    CHECK(testing::present(near).observed == noon);
    CHECK_FALSE(testing::present(near).suspect);
    CHECK(testing::present(far).skew == 3h);
    CHECK(testing::present(far).suspect);
}

TEST_CASE("A required part of a session cannot be null", "[session][facade][preconditions]")
{
    const testing::PreconditionTrap trap;

    CHECK_THROWS_AS(qvn::session::NotNull<std::unique_ptr<application::Telemetry>>(nullptr), testing::PreconditionViolation);
    CHECK_THROWS_AS(qvn::session::NotNull<std::shared_ptr<application::Diagnostics>>(nullptr), testing::PreconditionViolation);
    CHECK_NOTHROW(qvn::session::NotNull<std::shared_ptr<int>>(std::make_shared<int>(3)));
}

TEST_CASE("A session that was moved from may only be destroyed or assigned to", "[session][facade][preconditions]")
{
    const testing::PreconditionTrap trap;
    const auto state = new_state();
    auto session = make_session(state, three_channels());
    auto taker = std::move(session);

    // NOLINTNEXTLINE(bugprone-use-after-move) Justification: the case reads a moved-from object.
    CHECK_THROWS_AS(session.channels(), testing::PreconditionViolation);
    CHECK_THROWS_AS(session.lineup_origin(), testing::PreconditionViolation);
    CHECK_THROWS_AS(testing::discard(session.start_scan()), testing::PreconditionViolation);
    CHECK_THROWS_AS(session.stop_scan(), testing::PreconditionViolation);
    CHECK_THROWS_AS(session.scan_status(), testing::PreconditionViolation);
    CHECK_THROWS_AS(session.plans(), testing::PreconditionViolation);
    CHECK_THROWS_AS(testing::discard(session.open_channel(3)), testing::PreconditionViolation);
    CHECK_THROWS_AS(testing::discard(session.take_recording(3)), testing::PreconditionViolation);
    CHECK_THROWS_AS(testing::discard(session.guide_xmltv()), testing::PreconditionViolation);
    CHECK_THROWS_AS(session.signal(), testing::PreconditionViolation);
    CHECK_THROWS_AS(testing::discard(session.devices()), testing::PreconditionViolation);
    CHECK_THROWS_AS(testing::discard(session.passport(0)), testing::PreconditionViolation);
    session = std::move(taker);
    CHECK(session.channels().size() == 3);
}

TEST_CASE("A stream and a lease that were moved from may only be destroyed or assigned to", "[session][facade][preconditions]")
{
    const testing::PreconditionTrap trap;
    const auto state = new_state();
    auto session = make_session(state, three_channels());
    auto stream = session.open_channel(3);
    auto lease = session.take_recording(12);
    REQUIRE(stream);
    REQUIRE(lease);
    auto taken_stream = std::move(*stream);
    auto taken_lease = std::move(*lease);

    CHECK_THROWS_AS(testing::discard(stream->read(1ms)), testing::PreconditionViolation);
    CHECK_THROWS_AS(lease->id(), testing::PreconditionViolation);
    CHECK_THROWS_AS(lease->channel(), testing::PreconditionViolation);
    CHECK_THROWS_AS(lease->tuner(), testing::PreconditionViolation);
    CHECK_THROWS_AS(testing::discard(lease->release()), testing::PreconditionViolation);
    CHECK(taken_lease.channel() == 12);
}

TEST_CASE("The roles of a session each answer as the part they stand for", "[session][facade][access]")
{
    const auto state = new_state();
    auto session = make_session(state, three_channels(), 2);
    const auto held = qvntuner::SessionAccess().hold(session);
    REQUIRE(held);
    const auto* roles = testing::present(held).roles;

    CHECK(roles->lineup.snapshot().size() == 3);
    CHECK(static_cast<const application::ScanStatusSource*>(&roles->scan_control) == &roles->scan_status);
    CHECK(dynamic_cast<application::ScanJob*>(&roles->scan_control) == dynamic_cast<application::ScanJob*>(&roles->scan_plans));
    const auto* viewers = dynamic_cast<application::TunedChannelStreams*>(&roles->channels);
    REQUIRE(viewers != nullptr);
    CHECK(viewers == dynamic_cast<application::TunedChannelStreams*>(&roles->recordings));
    CHECK(viewers == dynamic_cast<application::TunedChannelStreams*>(&roles->multiplexes));
    CHECK(roles->signal.tuners() == 2);
    CHECK(roles->backend.tuners() == 2);
    CHECK(roles->inventory.list().has_value());
    CHECK(roles->probe == nullptr);
    CHECK(roles->plans.names() == std::vector<std::string_view>{"one"});
    CHECK(roles->carrier_plan.groups().size() == 1);
    CHECK(roles->guide.document().find("<tv") != std::string::npos);
    CHECK(roles->diagnostics.get() == state->diagnostics.get());
}

TEST_CASE("A refresh of the guide that was never started says so", "[session][facade][guide]")
{
    const auto state = new_state();
    const auto session = make_session(state, three_channels());

    const auto status = session.guide_refresh_status();

    CHECK_FALSE(status.running);
    CHECK(status.total == 0);
    CHECK(status.outcome == qvntuner::GuideRefreshOutcome::none);
    CHECK_FALSE(status.refusal.has_value());
}

TEST_CASE("A refresh of the guide over an empty line-up is refused and the refusal is remembered", "[session][facade][guide]")
{
    const auto state = new_state();
    auto session = make_session(state);

    const auto started = session.start_guide_refresh();

    REQUIRE_FALSE(started);
    CHECK(started.error() == Error::guide_refresh_empty_lineup);
    CHECK(session.guide_refresh_status().refusal == std::optional<Error>(Error::guide_refresh_empty_lineup));
}

TEST_CASE("A refresh of the guide runs, is refused a second start, and stops on request", "[session][facade][guide]")
{
    const auto state = new_state();
    auto session = make_session(state, three_channels());

    REQUIRE(session.start_guide_refresh());
    const auto again = session.start_guide_refresh();

    CHECK(session.guide_refresh_status().running);
    CHECK(session.guide_refresh_status().total == 2);
    REQUIRE_FALSE(again);
    CHECK(again.error() == Error::guide_refresh_running);
    session.stop_guide_refresh();
    CHECK(qvn::testing::eventually([&] { return !session.guide_refresh_status().running; }));
    CHECK(session.guide_refresh_status().outcome == qvntuner::GuideRefreshOutcome::interrupted);
}

TEST_CASE("A refresh whose receptions fault gives up each carrier and ends", "[session][facade][guide][faults]")
{
    const auto state = new_state();
    state->stream_fault = testing::Fault::runtime;
    auto session = make_session(state, three_channels());

    REQUIRE(session.start_guide_refresh());

    REQUIRE(qvn::testing::eventually([&] { return !session.guide_refresh_status().running; }));
    const auto status = session.guide_refresh_status();
    CHECK(status.outcome == qvntuner::GuideRefreshOutcome::completed);
    CHECK(status.visited == 0);
    CHECK(status.skipped == 2);
}

TEST_CASE("Destroying a session does not wait for the dwell of a refresh of the guide", "[session][facade][guide]")
{
    const auto state = new_state();
    const auto clock = std::make_shared<testing::ManualSteadyClock>();
    auto session = std::make_unique<Session>(make_session(state, three_channels(), 1, {}, clock));
    REQUIRE(session->start_guide_refresh());
    REQUIRE(clock->until_paused(1, 10s));

    session.reset();

    SUCCEED("The pause ends only at a stop: the clock never moves.");
}

TEST_CASE("The generation of the snapshot is the one the session reports as soon as it is open", "[session][facade]")
{
    const auto state = new_state();
    auto dependencies = testing::dependencies_for(state);
    dependencies.persistence = qvn::session::NotNull<std::unique_ptr<qvn::application::LineupPersistence>>(std::make_unique<GenerationAfterLoad>());

    const auto session = testing::session_from(std::move(dependencies));

    CHECK(session.scan_status().generation == 7);
    CHECK(session.channels().size() == 1);
    CHECK_FALSE(session.scan_status().running);
}

// Each form of start_scan resolves to one overload.
static_assert(requires(Session& session) { session.start_scan(); });
static_assert(requires(Session& session) { session.start_scan(std::nullopt); });
static_assert(requires(Session& session) { session.start_scan("uk"); });
static_assert(requires(Session& session) { session.start_scan(std::string_view("uk")); });
static_assert(requires(Session& session) { session.start_scan(qvntuner::ConfiguredPlan{}); });
static_assert(requires(Session& session) { session.start_scan(qvntuner::NamedPlan{"uk"}); });
static_assert(requires(Session& session, const qvntuner::ScanRequest& request) { session.start_scan(request); });
static_assert(!std::is_convertible_v<const char*, qvntuner::ScanRequest>, "A text names a plan only through the overload that takes a name.");

TEST_CASE("A logo is kept by identity before the service is scanned and shows on the channel once it is", "[session][facade][logo]")
{
    const auto state = new_state();
    auto session = make_session(state);
    const qvntuner::ChannelIdentity identity{1, 1, 2};
    const auto stored = session.set_channel_logo(identity, logo_png(80));
    REQUIRE(stored.has_value());
    CHECK(stored->format == qvntuner::LogoFormat::png);
    CHECK(stored->size == 80);
    CHECK(stored->version.size() == 32);
    CHECK(session.channels().empty());

    auto restored = make_session(state, three_channels());
    CHECK_FALSE(restored.find_channel(identity)->logo.has_value());
    REQUIRE(restored.set_channel_logo(identity, logo_png(80)).has_value());
    const auto found = restored.find_channel(identity);
    REQUIRE(found.has_value());
    REQUIRE(found->logo.has_value());
    CHECK(found->logo->version == stored->version);
    const auto listed = restored.channels();
    CHECK(std::ranges::count_if(listed, [](const qvntuner::Channel& channel) { return channel.logo.has_value(); }) == 1);
}

TEST_CASE("A logo is read back whole and removed once", "[session][facade][logo]")
{
    auto session = make_session(new_state());
    const qvntuner::ChannelIdentity identity{9, 9, 9};
    const auto image = logo_png(300);
    REQUIRE(session.set_channel_logo(identity, image).has_value());

    const auto read = session.channel_logo(identity);
    REQUIRE(read.has_value());
    CHECK(read->bytes == image);
    CHECK(read->info.size == 300);
    CHECK(session.remove_channel_logo(identity).has_value());
    CHECK(session.remove_channel_logo(identity).error() == Error::logo_absent);
    CHECK(session.channel_logo(identity).error() == Error::logo_absent);
}

TEST_CASE("A logo the archive cannot keep is refused with the error that names why", "[session][facade][logo]")
{
    auto session = make_session(new_state());
    const qvntuner::ChannelIdentity identity{1, 2, 3};
    const std::vector<std::uint8_t> svg{0x3C, 0x73, 0x76, 0x67, 0x3E};

    CHECK(session.set_channel_logo(identity, svg).error() == Error::logo_unsupported);
    CHECK(session.set_channel_logo(identity, {}).error() == Error::logo_too_large);
    CHECK(session.set_channel_logo(identity, logo_png(qvntuner::max_logo_bytes + 1)).error() == Error::logo_too_large);
    CHECK(session.set_channel_logo(identity, logo_png(qvntuner::max_logo_bytes)).has_value());
    CHECK(session.channel_logo(identity)->bytes.size() == qvntuner::max_logo_bytes);
}

TEST_CASE("The line-up of a session with many logos reads each image once, however often it is listed", "[session][facade][logo][performance]")
{
    constexpr std::uint16_t services = 120;
    auto storage = std::make_unique<CountingStorage>();
    auto* counting = storage.get();
    std::vector<application::Channel> restored;
    for (std::uint16_t at = 1; at <= services; ++at) {
        REQUIRE(counting->inner.write({1, 1, domain::ServiceId(at)}, application::LogoKind::png, qvn::testing::logo_image(qvn::testing::LogoImage::png, 64, 0x11)).has_value());
        restored.push_back(restored_channel(at, at, 546'000'000));
    }
    auto dependencies = testing::dependencies_for(new_state(), std::move(restored));
    dependencies.logo_storage = std::move(storage);
    auto assembled = qvntuner::SessionAccess().assemble(std::move(dependencies), {});
    REQUIRE(assembled);
    auto& session = *assembled;

    // Opening reads no image; the first line-up reads each once.
    REQUIRE(counting->reads == 0);
    for (int round = 0; round < 3; ++round) {
        const auto listed = session.channels();
        REQUIRE(listed.size() == services);
        CHECK(std::ranges::count_if(listed, [](const qvntuner::Channel& channel) { return channel.logo.has_value(); }) == services);
        REQUIRE(session.find_channel({1, 1, 7}).has_value());
        CHECK(counting->reads == services);
    }
    REQUIRE(session.set_channel_logo({1, 1, 9}, logo_png(80)).has_value());
    CHECK(session.channels().size() == services);
    CHECK(counting->reads == services);
}

TEST_CASE("A logo the caller sends and the archive refuses is a line at debug level and never above it", "[session][facade][logo][logging]")
{
    using qvn::application::DiagnosticLevel;
    const auto state = new_state();
    auto session = make_session(state);
    const qvntuner::ChannelIdentity identity{1, 2, 3};

    CHECK(session.set_channel_logo(identity, std::vector<std::uint8_t>{0x3C, 0x73, 0x76, 0x67}).error() == Error::logo_unsupported);
    CHECK(session.set_channel_logo(identity, {}).error() == Error::logo_too_large);

    CHECK(state->diagnostics->count(DiagnosticLevel::debug, "session.logo_refused") == 2);
    CHECK(state->diagnostics->count(DiagnosticLevel::info, "session.logo_refused") == 0);
    CHECK(state->diagnostics->count(DiagnosticLevel::warning) == 0);
    CHECK(state->diagnostics->count(DiagnosticLevel::error) == 0);
}

TEST_CASE("A session whose archive holds the most logos refuses another service and replaces one it holds", "[session][facade][logo]")
{
    auto session = make_session(new_state());
    for (std::size_t at = 0; at < qvntuner::max_logos; ++at) {
        REQUIRE(session.set_channel_logo({static_cast<std::uint16_t>(at / 1024), static_cast<std::uint16_t>(at % 1024), 1}, logo_png()).has_value());
    }

    CHECK(session.set_channel_logo({9000, 9000, 9}, logo_png()).error() == Error::logo_store_full);
    CHECK(session.set_channel_logo({0, 5, 1}, logo_png(40)).has_value());
    REQUIRE(session.remove_channel_logo({0, 6, 1}).has_value());
    CHECK(session.set_channel_logo({9000, 9000, 9}, logo_png()).has_value());
}

TEST_CASE("The plans a session describes are the ones it names, each with its carriers and an estimate", "[session][facade][plans]")
{
    auto session = make_session(new_state());

    const auto names = session.plans();
    const auto infos = session.plan_infos();

    REQUIRE(infos.size() == names.size());
    for (std::size_t at = 0; at < infos.size(); ++at) {
        INFO(names[at]);
        CHECK(infos[at].name == names[at]);
        CHECK_FALSE(infos[at].title.empty());
        CHECK_FALSE(infos[at].systems.empty());
        CHECK(infos[at].carriers > 0);
        CHECK(infos[at].estimated >= 1s);
    }
}

TEST_CASE("A scan says what it was asked to visit", "[session][facade][scan][request]")
{
    const auto state = new_state();
    {
        const std::scoped_lock lock(state->mutex);
        state->lockable = {546'000'000};
        state->services = {application::ScannedService{1, 1, domain::ServiceId(0x10), std::nullopt, "Prova"}};
    }
    auto session = make_session(state);
    const auto finished = [&] { return session.scan_status().outcome != qvntuner::ScanOutcome::none; };

    REQUIRE(session.start_scan(qvntuner::ScanRequest{qvntuner::NamedPlan("one")}));
    REQUIRE(qvn::testing::eventually(finished));
    CHECK(session.scan_status().origin == qvntuner::ScanOrigin::named_plan);
    CHECK(session.scan_status().plan == "one");

    const auto chosen = qvntuner::ChosenCarriers::make({qvntuner::CarrierSpec::parse("546000000").value()});
    REQUIRE(chosen.has_value());
    REQUIRE(qvn::testing::eventually([&] { return !session.scan_status().running; }));
    REQUIRE(session.start_scan(qvntuner::ScanRequest{*chosen}));
    REQUIRE(qvn::testing::eventually(finished));
    CHECK(session.scan_status().origin == qvntuner::ScanOrigin::chosen_carriers);
    CHECK(session.scan_status().plan.empty());
    CHECK(session.channels().size() == 1);

    REQUIRE(qvn::testing::eventually([&] { return !session.scan_status().running; }));
    REQUIRE(session.start_scan(qvntuner::ScanRequest{qvntuner::ConfiguredPlan{}}));
    REQUIRE(qvn::testing::eventually(finished));
    CHECK(session.scan_status().origin == qvntuner::ScanOrigin::configured_plan);
}

TEST_CASE("A scan of a plan the table lacks is refused and leaves the origin of the last scan", "[session][facade][scan][request]")
{
    auto session = make_session(new_state());

    CHECK(session.start_scan(qvntuner::ScanRequest{qvntuner::NamedPlan("mars")}).error() == Error::unknown_plan);
    CHECK(session.scan_status().origin == qvntuner::ScanOrigin::none);
}

TEST_CASE("A channel is found by its identity, and the lowest number wins when a service is numbered twice", "[session][facade][identity]")
{
    auto session = make_session(new_state(), {restored_channel(12, 2, 546'000'000), restored_channel(5, 2, 682'000'000), restored_channel(40, 3, 682'000'000)});

    const auto twice = session.find_channel({1, 1, 2});
    const auto once = session.find_channel({1, 1, 3});

    REQUIRE(twice.has_value());
    CHECK(twice->number == 5);
    REQUIRE(once.has_value());
    CHECK(once->number == 40);
    CHECK(session.find_channel({1, 1, 9}).error() == Error::unknown_channel);
    CHECK(session.find_channel({0, 0, 0}).error() == Error::unknown_channel);
    CHECK(session.open_channel(qvntuner::ChannelIdentity{1, 1, 9}).error() == Error::unknown_channel);
}

TEST_CASE("A channel opened by its identity is the lowest-numbered one that carries the service, and a refusal holds no tuner", "[session][facade][identity][stream]")
{
    const auto state = new_state();
    auto session = make_session(state, {restored_channel(12, 2, 546'000'000), restored_channel(5, 2, 682'000'000), restored_channel(40, 3, 682'000'000)});

    CHECK(session.open_channel(qvntuner::ChannelIdentity{1, 1, 9}).error() == Error::unknown_channel);
    CHECK(state->publishing.load() == nullptr);
    {
        auto stream = session.open_channel(qvntuner::ChannelIdentity{1, 1, 2});
        REQUIRE(stream);
        REQUIRE(qvn::testing::eventually([&] { return state->publishing.load() != nullptr; }));
        CHECK(session.tuners().front().channel == 5);
    }
    CHECK(state->publishing.load() == nullptr);
    CHECK(session.open_channel(qvntuner::ChannelIdentity{1, 1, 3}));
}

TEST_CASE("A window of the guide is checked before the channel is looked for", "[session][facade][guide][window]")
{
    auto session = make_session(new_state(), three_channels());
    const auto from = std::chrono::sys_seconds(std::chrono::seconds(1'800'000'000));

    CHECK(session.guide_window(3, from, from).error() == Error::invalid_guide_window);
    CHECK(session.guide_window(3, from, from - 1s).error() == Error::invalid_guide_window);
    CHECK(session.guide_window(999, from, from).error() == Error::invalid_guide_window);
    CHECK(session.guide_window(3, from, from + std::chrono::hours(24 * 14) + 1s).error() == Error::invalid_guide_window);
    CHECK(session.guide_window(999, from, from + 1h).error() == Error::unknown_channel);
    using Seconds = std::chrono::sys_seconds;
    constexpr auto lowest = Seconds::min();
    constexpr auto highest = Seconds::max();
    CHECK(session.guide_window(3, lowest, highest).error() == Error::invalid_guide_window);
    CHECK(session.guide_window(3, lowest + 1s, highest).error() == Error::invalid_guide_window);
    CHECK(session.guide_window(3, lowest, Seconds{}).error() == Error::invalid_guide_window);
    CHECK(session.guide_window(999, lowest, highest).error() == Error::invalid_guide_window);
    CHECK(session.guide_window(3, highest, lowest).error() == Error::invalid_guide_window);
    CHECK(session.guide_window(3, highest - 1s, highest).has_value());
    const auto longest = session.guide_window(3, from, from + std::chrono::hours(24 * 14));
    REQUIRE(longest.has_value());
    CHECK(longest->empty());
    const auto shortest = session.guide_window(12, from, from + 1s);
    REQUIRE(shortest.has_value());
    CHECK(shortest->empty());
}

TEST_CASE("Readers of the line-up, the status and the plans never see a half-made scan while one runs and ends", "[session][facade][scan][concurrency]")
{
    const auto state = new_state();
    {
        const std::scoped_lock lock(state->mutex);
        state->lockable = {546'000'000};
        state->services = {application::ScannedService{1, 1, domain::ServiceId(0x10), std::nullopt, "Prova"}};
    }
    auto session = make_session(state);
    std::atomic<bool> stop{false};
    std::atomic<int> torn{0};
    std::atomic<int> unfinished{0};

    std::vector<std::jthread> readers;
    for (int reader = 0; reader < 3; ++reader) {
        readers.emplace_back([&] {
            while (!stop) {
                const auto status = session.scan_status();
                if (status.origin == qvntuner::ScanOrigin::named_plan && status.plan != "one") { ++torn; }
                if (status.origin == qvntuner::ScanOrigin::chosen_carriers && !status.plan.empty()) { ++torn; }
                for (const auto& channel : session.channels()) {
                    if (channel.name != "Prova" || channel.number == 0 || channel.frequency_hz != 546'000'000 || channel.original_network != 1) { ++torn; }
                }
                if (session.plan_infos().size() != session.plans().size()) { ++torn; }
                testing::discard(session.find_channel({1, 1, 0x10}));
            }
        });
    }
    readers.emplace_back([&] {
        const auto chosen = qvntuner::ChosenCarriers::make({qvntuner::CarrierSpec::parse("546000000").value()});
        for (int round = 0; round < 6; ++round) {
            (void)session.start_scan(round % 2 == 0 ? qvntuner::ScanRequest{qvntuner::NamedPlan("one")} : qvntuner::ScanRequest{*chosen});
            if (!qvn::testing::eventually([&] { return !session.scan_status().running; }, 10s)) { ++unfinished; }
        }
        stop = true;
    });
    readers.clear();

    CHECK(unfinished == 0);
    CHECK(torn == 0);
}

TEST_CASE("A scan of chosen carriers writes how many it accepted at Info and nothing at Warning or Error", "[session][facade][scan][logging]")
{
    const auto state = new_state();
    auto session = make_session(state);
    const auto chosen = qvntuner::ChosenCarriers::make({qvntuner::CarrierSpec::parse("546000000").value(), qvntuner::CarrierSpec::parse("a:177000000").value()});
    REQUIRE(chosen.has_value());

    REQUIRE(session.start_scan(qvntuner::ScanRequest{*chosen}));

    using qvn::application::DiagnosticLevel;
    CHECK(state->diagnostics->count(DiagnosticLevel::info, "session.chosen_carriers") == 1);
    CHECK(state->diagnostics->last_message("session.chosen_carriers").find("2 chosen carriers") != std::string::npos);
    CHECK(state->diagnostics->count(DiagnosticLevel::warning, "session.chosen_carriers_refused") == 0);
    CHECK(state->diagnostics->count(DiagnosticLevel::error) == 0);
    // No line names a carrier, which is no personal datum.
    CHECK(state->diagnostics->last_message("session.chosen_carriers").find("546000000") == std::string::npos);
    REQUIRE(qvn::testing::eventually([&] { return !session.scan_status().running; }));
}

TEST_CASE("A session with a refresh, a lease, a stream and a subscription ends every part in order and tells its end once", "[session][facade][teardown]")
{
    /// @brief Counts the events it hears and the end of the session among them.
    class CountEnds final : public qvntuner::EventSink {
    public:
        /// @inheritdoc
        void deliver(const qvntuner::Event& event) noexcept override
        {
            if (std::holds_alternative<qvntuner::EndedEvent>(event.body)) { ++ended; }
            ++heard;
        }
        /// @brief How many ends were heard.
        std::atomic<int> ended{0};
        /// @brief How many events were heard.
        std::atomic<int> heard{0};
    };
    const auto state = new_state();
    auto session = std::make_unique<Session>(make_session(state, three_channels()));
    const auto sink = std::make_shared<CountEnds>();
    auto subscription = session->subscribe(sink);
    REQUIRE(subscription);
    REQUIRE(session->start_guide_refresh());
    auto lease = session->take_recording(3);
    REQUIRE(lease);
    auto stream = session->open_recording(*lease);
    REQUIRE(stream);

    session.reset();

    CHECK(qvn::testing::eventually([&] { return sink->ended.load() == 1; }));
    const auto read = stream->read(10ms);
    REQUIRE_FALSE(read);
    CHECK(read.error() == qvntuner::StreamEnd::source_ended);
    CHECK(lease->release().has_value());
    CHECK_FALSE(subscription->active());
    CHECK(sink->ended == 1);
}

TEST_CASE("The components of an open channel are those of the programme map being read, with kind and language, though the line-up knows nothing of them", "[session][facade][components]")
{
    const auto state = new_state();
    auto session = make_session(state, {restored_channel(5, 1, 546'000'000)});
    auto stream = session.open_channel(5);
    REQUIRE(stream.has_value());
    REQUIRE(qvn::testing::eventually([&] { return state->publishing.load() != nullptr; }));
    state->publishing.load()->publish(qvn::testing::synthetic::stream_of(service_with(0x101, "ita")));
    std::vector<std::uint8_t> buffer(188 * 64);
    static_cast<void>(stream->read(buffer, 5s));

    const auto described = stream->components();
    REQUIRE(described.size() == 5);
    REQUIRE(std::holds_alternative<qvntuner::VideoStream>(described[0]));
    REQUIRE(std::holds_alternative<qvntuner::AudioStream>(described[1]));
    REQUIRE(std::holds_alternative<qvntuner::SubtitleStream>(described[2]));
    REQUIRE(std::holds_alternative<qvntuner::TeletextStream>(described[3]));
    REQUIRE(std::holds_alternative<qvntuner::DataStream>(described[4]));
    CHECK(std::get<qvntuner::AudioStream>(described[1]).language == "ita");
    CHECK(std::get<qvntuner::AudioStream>(described[1]).pid == 0x101);
    CHECK(std::get<qvntuner::SubtitleStream>(described[2]).language == "eng");
    CHECK(std::get<qvntuner::TeletextStream>(described[3]).language == "deu");
}

TEST_CASE("The components follow a programme map that changes during the stream", "[session][facade][components]")
{
    const auto state = new_state();
    auto session = make_session(state, {restored_channel(5, 1, 546'000'000)});
    auto stream = session.open_channel(5);
    REQUIRE(stream.has_value());
    REQUIRE(qvn::testing::eventually([&] { return state->publishing.load() != nullptr; }));
    std::vector<std::uint8_t> buffer(188 * 64);
    state->publishing.load()->publish(qvn::testing::synthetic::stream_of(service_with(0x101, "ita")));
    static_cast<void>(stream->read(buffer, 5s));
    REQUIRE(stream->components().size() == 5);
    CHECK(std::get<qvntuner::AudioStream>(stream->components()[1]).language == "ita");

    state->publishing.load()->publish(qvn::testing::synthetic::stream_of(service_with(0x111, "fra"), qvn::testing::synthetic::Build{.version = 1, .first_counter = 1}));
    static_cast<void>(stream->read(buffer, 5s));
    const auto after = stream->components();
    REQUIRE(after.size() == 5);
    REQUIRE(std::holds_alternative<qvntuner::AudioStream>(after[1]));
    CHECK(std::get<qvntuner::AudioStream>(after[1]).language == "fra");
    CHECK(std::get<qvntuner::AudioStream>(after[1]).pid == 0x111);
}

TEST_CASE("The codec of an audio component is read from the stream type of the programme map, and a type that names none stays unrecognised", "[session][facade][components]")
{
    const std::vector<std::pair<std::uint8_t, qvntuner::AudioCodec>> types{{0x03, qvntuner::AudioCodec::mpeg}, {0x04, qvntuner::AudioCodec::mpeg},
        {0x0F, qvntuner::AudioCodec::aac}, {0x11, qvntuner::AudioCodec::aac}, {0x1C, qvntuner::AudioCodec::unrecognised},
        {0x81, qvntuner::AudioCodec::ac3}, {0x82, qvntuner::AudioCodec::dts}, {0x87, qvntuner::AudioCodec::eac3}};
    qvn::testing::synthetic::Source source;
    source.clock = 0x100;
    for (std::size_t at = 0; at < types.size(); ++at) {
        const auto pid = static_cast<std::uint16_t>(0x101 + at);
        source.components.push_back({pid, "audio", "ita"});
        source.stream_types[pid] = types[at].first;
    }

    const auto state = new_state();
    auto session = make_session(state, {restored_channel(5, 1, 546'000'000)});
    auto stream = session.open_channel(5);
    REQUIRE(stream.has_value());
    REQUIRE(qvn::testing::eventually([&] { return state->publishing.load() != nullptr; }));
    state->publishing.load()->publish(qvn::testing::synthetic::stream_of(source));
    std::vector<std::uint8_t> buffer(188 * 64);
    static_cast<void>(stream->read(buffer, 5s));

    const auto described = stream->components();
    REQUIRE(described.size() == types.size());
    for (std::size_t at = 0; at < types.size(); ++at) {
        REQUIRE(std::holds_alternative<qvntuner::AudioStream>(described[at]));
        INFO("stream type " << static_cast<int>(types[at].first));
        CHECK(std::get<qvntuner::AudioStream>(described[at]).codec == types[at].second);
    }
}

TEST_CASE("The codec of a private stream is read from its descriptors, and a tag the table does not list leaves a stream that is no sound", "[session][facade][components]")
{
    const std::vector<std::pair<std::uint8_t, qvntuner::AudioCodec>> tags{{0x6A, qvntuner::AudioCodec::ac3}, {0x7A, qvntuner::AudioCodec::eac3},
        {0x7B, qvntuner::AudioCodec::dts}, {0x7C, qvntuner::AudioCodec::aac}};
    qvn::testing::synthetic::Source source;
    source.clock = 0x100;
    for (std::size_t at = 0; at < tags.size(); ++at) {
        const auto pid = static_cast<std::uint16_t>(0x101 + at);
        source.components.push_back({pid, "audio", "ita"});
        source.stream_types[pid] = 0x06;
        source.extra_descriptors[pid] = {tags[at].first, 0x00};
    }
    source.components.push_back({0x105, "audio", "ita"});
    source.stream_types[0x105] = 0x06;
    source.extra_descriptors[0x105] = {0x05, 0x04, 'C', 'U', 'E', 'I'};
    source.components.push_back({0x106, "audio", "ita"});
    source.stream_types[0x106] = 0x1C;
    source.extra_descriptors[0x106] = {0x6A, 0x00};

    const auto state = new_state();
    auto session = make_session(state, {restored_channel(5, 1, 546'000'000)});
    auto stream = session.open_channel(5);
    REQUIRE(stream.has_value());
    REQUIRE(qvn::testing::eventually([&] { return state->publishing.load() != nullptr; }));
    state->publishing.load()->publish(qvn::testing::synthetic::stream_of(source));
    std::vector<std::uint8_t> buffer(188 * 64);
    static_cast<void>(stream->read(buffer, 5s));

    const auto described = stream->components();
    REQUIRE(described.size() == tags.size() + 2);
    for (std::size_t at = 0; at < tags.size(); ++at) {
        REQUIRE(std::holds_alternative<qvntuner::AudioStream>(described[at]));
        INFO("descriptor tag " << static_cast<int>(tags[at].first));
        CHECK(std::get<qvntuner::AudioStream>(described[at]).codec == tags[at].second);
        CHECK(std::get<qvntuner::AudioStream>(described[at]).language == "ita");
    }
    CHECK(std::holds_alternative<qvntuner::DataStream>(described[tags.size()]));
    REQUIRE(std::holds_alternative<qvntuner::AudioStream>(described[tags.size() + 1]));
    CHECK(std::get<qvntuner::AudioStream>(described[tags.size() + 1]).codec == qvntuner::AudioCodec::unrecognised);
}