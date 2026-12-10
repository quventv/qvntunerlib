#include <chrono>
#include <memory>
#include <thread>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "fake_backend.hpp"
#include "session/session_access.hpp"

using namespace std::chrono_literals;
using qvntuner::Error;
using qvntuner::Session;

namespace {

using namespace qvn;

std::shared_ptr<testing::FakeBackendState> new_state()
{
    return std::make_shared<testing::FakeBackendState>();
}

application::Channel restored_channel(std::uint32_t number, std::uint16_t service, std::uint64_t hertz)
{
    return application::Channel{application::NumberedService{application::ScannedService{1, 1, domain::ServiceId(service), std::nullopt, "Rete"}, number},
        std::make_shared<domain::TerrestrialMultiplex>(*domain::Frequency::from_hertz(hertz), 8'000'000, std::nullopt)};
}

std::vector<application::Channel> three_channels()
{
    return {restored_channel(12, 2, 546'000'000), restored_channel(3, 1, 546'000'000), restored_channel(40, 3, 682'000'000)};
}

Session make_session(const std::shared_ptr<testing::FakeBackendState>& state, std::vector<application::Channel> restored = {}, std::size_t tuners = 1,
    qvntuner::Options options = {})
{
    auto session = qvntuner::SessionAccess().assemble(testing::dependencies_for(state, std::move(restored), tuners), options);
    REQUIRE(session);
    return std::move(*session);
}

template <typename Condition>
bool within_two_seconds(Condition condition)
{
    const auto until = std::chrono::steady_clock::now() + 2s;
    while (!condition() && std::chrono::steady_clock::now() < until) { std::this_thread::sleep_for(2ms); }
    return condition();
}

} // namespace

TEST_CASE("A session is refused for an option out of range, a missing part or a plan the table lacks", "[session][facade]")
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

    auto missing = testing::dependencies_for(state);
    missing.persistence.reset();
    CHECK(qvntuner::SessionAccess().assemble(std::move(missing), {}).error() == Error::invalid_option);
    auto no_plans = testing::dependencies_for(state);
    no_plans.plans.reset();
    CHECK(qvntuner::SessionAccess().assemble(std::move(no_plans), {}).error() == Error::invalid_option);
    auto no_log = testing::dependencies_for(state);
    no_log.log.reset();
    CHECK(qvntuner::SessionAccess().assemble(std::move(no_log), {}).error() == Error::invalid_option);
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
    CHECK(session.guide_xmltv().find("<tv") != std::string::npos);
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
    REQUIRE(within_two_seconds([&] { return session.scan_status().outcome != qvntuner::ScanOutcome::none; }));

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
        REQUIRE(within_two_seconds([&] { return state->publishing.load() != nullptr; }));
        const std::vector<std::uint8_t> bytes{1, 2, 3};
        state->publishing.load()->publish(bytes);

        const auto read = stream->read(1s);

        REQUIRE(read);
        CHECK(*read == bytes);
        const auto idle = stream->read(10ms);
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
    REQUIRE(within_two_seconds([&] { return state->publishing.load() != nullptr; }));

    state->publishing.load()->close();

    const auto read = stream->read(1s);
    REQUIRE_FALSE(read);
    CHECK(read.error() == qvntuner::StreamEnd::source_ended);
}

TEST_CASE("A recording is held, opened for its own channel only, and released twice without a fault", "[session][facade][recording]")
{
    const auto state = new_state();
    auto session = make_session(state, three_channels());

    const auto lease = session.take_recording(12);
    REQUIRE(lease);
    CHECK(lease->channel == 12);
    CHECK_FALSE(lease->id.empty());
    CHECK(session.take_recording(99).error() == Error::unknown_channel);

    auto wrong = *lease;
    wrong.channel = 3;
    CHECK(session.open_recording(wrong).error() == Error::lease_channel_mismatch);
    auto unknown = *lease;
    unknown.id = "absent";
    CHECK(session.open_recording(unknown).error() == Error::lease_unknown);
    const auto stream = session.open_recording(*lease);
    CHECK(stream);

    CHECK(session.release_recording(lease->id));
    CHECK(session.release_recording(lease->id));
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
    const auto* before = qvntuner::SessionAccess().roles_of(session);
    REQUIRE(before);
    CHECK(before->lineup.snapshot().size() == 3);

    auto moved = std::move(session);

    CHECK(qvntuner::SessionAccess().roles_of(moved) == before);
    CHECK(qvntuner::SessionAccess().roles_of(session) == nullptr);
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