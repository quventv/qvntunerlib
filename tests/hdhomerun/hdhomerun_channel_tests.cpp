#include <catch2/catch_test_macros.hpp>

#include "adapters/hdhomerun/hdhomerun_channel.hpp"
#include "adapters/hdhomerun/hdhomerun_signal.hpp"

using namespace qvn;

TEST_CASE("HDHomeRun readings distinguish genuine zero from missing or out-of-range percentages", "[hdhomerun][signal]")
{
    const adapters::HdHomeRunSignal reader;
    const auto endpoints = reader.read(true, "ch=auto lock=8vsb ss=0 snq=100 seq=90");
    REQUIRE(endpoints.strength);
    REQUIRE(endpoints.quality);
    CHECK(endpoints.locked);
    CHECK(endpoints.strength->value == 0);
    CHECK(endpoints.quality->value == 100);
    CHECK(endpoints.strength->unit == application::SignalUnit::percent);
    CHECK_FALSE(endpoints.noise_ratio);
    const auto absent = reader.read(false, "lock=none seq=0");
    CHECK_FALSE(absent.locked);
    CHECK_FALSE(absent.strength);
    CHECK_FALSE(absent.quality);
    const auto invalid = reader.read(true, "ss=101 snq=70");
    CHECK_FALSE(invalid.strength);
    REQUIRE(invalid.quality);
    CHECK(invalid.quality->value == 70);
    const auto duplicate = reader.read(true, "ss=75 ss=76 snq=101");
    CHECK_FALSE(duplicate.strength);
    CHECK_FALSE(duplicate.quality);
}

TEST_CASE("An HDHomeRun carrier cannot silently discard a satellite polarisation or a PLP")
{
    adapters::HdHomeRunChannel channel;
    const auto frequency = *domain::Frequency::from_hertz(546'000'000);
    const auto selected = channel.encode(domain::TerrestrialMultiplex(frequency, 8'000'000, *domain::Plp::from(1)));
    REQUIRE_FALSE(selected);
    CHECK(selected.error() == application::TunerError::plp_unsupported);
    CHECK_FALSE(channel.encode(domain::SatelliteMultiplex(frequency, domain::Polarisation::horizontal, 27'500'000, domain::SatelliteGeneration::second)));
    CHECK_FALSE(channel.encode(domain::AtscMultiplex(*domain::Frequency::from_hertz(12'750'000'000))));
    CHECK_FALSE(channel.encode(domain::TerrestrialMultiplex(frequency, 7'500'000, std::nullopt)));
    REQUIRE((channel.encode(domain::TerrestrialMultiplex(frequency, 8'000'000, std::nullopt)) == "auto:546000000"));
}

#include <chrono>

#include "adapters/hdhomerun/hdhomerun_backend.hpp"

TEST_CASE("An invalid HDHomeRun source is not treated as a discovered device")
{
    adapters::HdHomeRunBackend backend(application::BackendRequest{std::string(64, 'x')}, std::chrono::milliseconds::zero());
    const auto devices = backend.inventory()->list();
    REQUIRE_FALSE(devices);
    CHECK(devices.error() == application::TunerError::failed);
    auto tuner = backend.tuner(0);
    const auto carrier = domain::AtscMultiplex(*domain::Frequency::from_hertz(546'000'000));
    CHECK(tuner->tune(carrier, nullptr).error() == application::TunerError::failed);
}

TEST_CASE("A device that does not say how many tuners it has is taken for one, after the tries the backend allows")
{
    const adapters::HdHomeRunBackend backend(application::BackendRequest{std::string(64, 'x')}, std::chrono::milliseconds::zero());

    CHECK(backend.tuners() == 1);
    CHECK(adapters::HdHomeRunBackend::count_attempts == 3);
}

TEST_CASE("HDHomeRun encodes automatic terrestrial and cable carriers without truncating the frequency")
{
    adapters::HdHomeRunChannel channel;
    CHECK((channel.encode(domain::AtscMultiplex(*domain::Frequency::from_hertz(42'000'000))) == "auto:42000000"));
    CHECK((channel.encode(domain::CableMultiplex(*domain::Frequency::from_hertz(1'002'000'000), 6'900'000)) == "auto:1002000000"));
    CHECK_FALSE(channel.encode(domain::AtscMultiplex(*domain::Frequency::from_hertz(4'294'967'296ULL))));
}

TEST_CASE("HDHomeRun automatic modulation accepts a second-generation carrier without a selected pipe")
{
    adapters::HdHomeRunChannel channel;
    const auto frequency = *domain::Frequency::from_hertz(546'000'000);
    CHECK((channel.encode(domain::TerrestrialMultiplex(frequency, 8'000'000, std::nullopt, domain::TerrestrialGeneration::second)) == "auto:546000000"));
}

#include <sstream>
#include <spdlog/sinks/ostream_sink.h>

TEST_CASE("A missing decoder warning goes once to the host-installed default logger")
{
    const auto previous = spdlog::default_logger();
    struct Restore {
        std::shared_ptr<spdlog::logger> logger;
        ~Restore() { spdlog::set_default_logger(std::move(logger)); }
    } restore{previous};
    std::ostringstream output;
    auto log = std::make_shared<spdlog::logger>("captured", std::make_shared<spdlog::sinks::ostream_sink_mt>(output));
    log->set_level(spdlog::level::debug);
    spdlog::set_default_logger(log);
    adapters::HdHomeRunBackend backend(application::BackendRequest{std::string(64, 'x')}, std::chrono::milliseconds::zero());
    auto tuner = backend.tuner(0);
    const auto carrier = domain::AtscMultiplex(*domain::Frequency::from_hertz(546'000'000));
    REQUIRE_FALSE(tuner->tune(carrier, nullptr));
    REQUIRE_FALSE(tuner->tune(carrier, nullptr));
    const auto text = output.str();
    const auto first = text.find("The build has no multiplex decoder for HDHomeRun reception.");
    REQUIRE(first != std::string::npos);
    CHECK(text.find("The build has no multiplex decoder for HDHomeRun reception.", first + 1) == std::string::npos);
}

#include "fake_hdhomerun.hpp"

TEST_CASE("The libhdhomerun adapter discovers, locks, receives and releases a scripted local device", "[hdhomerun][wire]")
{
    using namespace std::chrono_literals;
    qvn::testing::FakeHdHomeRun fake;
    REQUIRE(fake.ready());
    CHECK((adapters::HdHomeRunSession::count(qvn::testing::FakeHdHomeRun::address) == 2));
    CHECK(adapters::HdHomeRunBackend(application::BackendRequest{std::string(qvn::testing::FakeHdHomeRun::address)}, 0ms).tuners() == 2);
    adapters::HdHomeRunSession session(qvn::testing::FakeHdHomeRun::address, 0, 500ms);
    const auto carrier = domain::TerrestrialMultiplex(*domain::Frequency::from_hertz(546'000'000), 8'000'000, std::nullopt);
    fake.busy(true);
    const auto blocked = session.start(carrier);
    REQUIRE_FALSE(blocked);
    CHECK(blocked.error() == application::TunerError::busy);
    fake.busy(false);
    fake.omit_lock(true);
    const auto missing = session.start(carrier);
    REQUIRE_FALSE(missing);
    CHECK(missing.error() == application::TunerError::no_signal);
    fake.omit_lock(false);
    REQUIRE(session.start(carrier));
    const auto reading = session.signal();
    REQUIRE(reading);
    CHECK(reading->locked);
    REQUIRE(reading->strength);
    CHECK(reading->strength->value == 70);
    CHECK_FALSE(reading->noise_ratio);
    REQUIRE(reading->quality);
    CHECK(reading->quality->value == 65);
    CHECK(reading->quality->unit == application::SignalUnit::percent);
    const auto until = std::chrono::steady_clock::now() + 2s;
    std::vector<std::uint8_t> bytes;
    while (bytes.empty() && std::chrono::steady_clock::now() < until) {
        const auto received = session.packets();
        bytes.assign(received.begin(), received.end());
        std::this_thread::sleep_for(10ms);
    }
    REQUIRE_FALSE(bytes.empty());
    CHECK(bytes.size() % 188 == 0);
    for (std::size_t at = 0; at < bytes.size(); at += 188) {
        CHECK(bytes[at] == 0x47);
        CHECK(bytes[at + 1] == 0x1f);
    }
    session.stop();
    const auto commands = fake.commands();
    CHECK(std::ranges::any_of(commands, [](const auto& command) { return command.first == "/tuner0/channel" && command.second == "auto:546000000"; }));
    CHECK(std::ranges::any_of(commands, [](const auto& command) { return command.first == "/tuner0/target" && command.second == "none"; }));
    REQUIRE_FALSE(commands.empty());
    CHECK(commands.back() == qvn::testing::FakeHdHomeRun::Command{"/tuner0/lockkey","none"});
}
