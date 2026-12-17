#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <format>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <spdlog/logger.h>
#include <spdlog/pattern_formatter.h>
#include <spdlog/sinks/ostream_sink.h>

#include "../support/eventually.hpp"
#include "../support/recording_diagnostics.hpp"
#include "../support/rejecting_log_sink.hpp"
#include "adapters/satip/satip_backend.hpp"
#include "adapters/satip/satip_keepalive.hpp"
#include "adapters/satip/satip_query.hpp"
#include "adapters/satip/satip_session.hpp"
#include "adapters/satip/satip_signal.hpp"
#include "adapters/satip/satip_status.hpp"
#include "adapters/spdlog_diagnostics.hpp"
#include "application/log_failure_counter.hpp"
#include "application/silent_diagnostics.hpp"
#include "fake_satip.hpp"

using namespace qvn;
using namespace std::chrono_literals;

TEST_CASE("SAT>IP query carries exactly the known carrier fields and never guesses a satellite parameter")
{
    adapters::SatIpQuery query;
    const auto uhf = *domain::Frequency::from_hertz(546'250'000);
    const auto transponder = *domain::Frequency::from_hertz(11'361'750'000);
    CHECK((query.encode(domain::TerrestrialMultiplex(uhf, 8'000'000, *domain::Plp::from(7))) ==
        "freq=546.25&bw=8&msys=dvbt2&plp=7&pids=all"));
    CHECK((query.encode(domain::TerrestrialMultiplex(uhf, 1'712'000, std::nullopt, domain::TerrestrialGeneration::second)) ==
        "freq=546.25&bw=1.712&msys=dvbt2&pids=all"));
    CHECK((query.encode(domain::CableMultiplex(uhf, 6'900'000)) == "freq=546.25&msys=dvbc&sr=6900&pids=all"));
    CHECK((query.encode(domain::SatelliteMultiplex(transponder, domain::Polarisation::vertical, 27'500'000, domain::SatelliteGeneration::first)) ==
        "src=1&freq=11361.75&pol=v&msys=dvbs&sr=27500&ro=0.35&mtype=qpsk&plts=off&pids=all"));
    CHECK((query.encode(domain::SatelliteMultiplex(transponder, domain::Polarisation::horizontal, 30'000'000, domain::SatelliteGeneration::second)) ==
        "src=1&freq=11361.75&pol=h&msys=dvbs2&sr=30000&pids=all"));
    CHECK_FALSE(query.encode(domain::TerrestrialMultiplex(uhf, 9'000'000, std::nullopt)));
    CHECK_FALSE(query.encode(domain::CableMultiplex(uhf, 0)));
    CHECK_FALSE(query.encode(domain::AtscMultiplex(uhf)));
}

TEST_CASE("A SAT>IP reception announcement refuses bad framing and invalid signal values")
{
    const adapters::SatIpSignal decoder;
    const std::string text = "ver=1.1;tuner=1,255,1,15,546,8,dvbt2,,,,,,;pids=all";
    std::vector<std::uint8_t> body{0,0,0,static_cast<std::uint8_t>(text.size())};
    body.insert(body.end(), text.begin(), text.end());
    const auto reading = decoder.read(0x53455331u, body);
    REQUIRE(reading);
    CHECK(reading->locked);
    REQUIRE(reading->strength);
    CHECK(reading->strength->value == 255);
    REQUIRE(reading->quality);
    CHECK(reading->quality->value == 100);
    CHECK_FALSE(reading->noise_ratio);
    CHECK_FALSE(decoder.read(0x12345678u, body));
    CHECK_FALSE(decoder.read(0x53455331u, std::span(body).first(3)));
    body[1] = 1;
    CHECK_FALSE(decoder.read(0x53455331u, body));
    body[1] = 0;
    ++body[3];
    CHECK_FALSE(decoder.read(0x53455331u, body));
    --body[3];
    const std::string invalid = "ver=1.1;tuner=1,256,2,16,546";
    std::vector<std::uint8_t> bad{0,0,0,static_cast<std::uint8_t>(invalid.size())};
    bad.insert(bad.end(), invalid.begin(), invalid.end());
    CHECK_FALSE(decoder.read(0x53455331u, bad));
}

TEST_CASE("The real RTSP client follows the loopback SAT>IP stream ID, media lock and teardown", "[satip][wire]")
{
    testing::FakeSatIp server;
    REQUIRE(server.ready());
    testing::RecordingDiagnostics diagnostics;
    adapters::SatIpSession session(server.origin(), 0, 1200ms, diagnostics);
    CHECK(session.present());
    const auto carrier = domain::TerrestrialMultiplex(*domain::Frequency::from_hertz(546'000'000), 8'000'000, *domain::Plp::from(7));
    server.busy(true);
    const auto refused = session.start(carrier);
    REQUIRE_FALSE(refused);
    CHECK(refused.error() == application::TunerError::busy);
    server.busy(false);
    server.locked(false);
    const auto no_lock = session.start(carrier);
    REQUIRE_FALSE(no_lock);
    CHECK(no_lock.error() == application::TunerError::no_signal);
    server.locked(true);
    REQUIRE(session.start(carrier));
    const auto reading = session.signal();
    REQUIRE(reading);
    CHECK(reading->locked);
    REQUIRE(reading->quality);
    CHECK(reading->quality->value == 80);
    const auto until = std::chrono::steady_clock::now() + 2s;
    std::vector<std::uint8_t> bytes;
    while (bytes.empty() && std::chrono::steady_clock::now() < until) {
        const auto packets = session.packets();
        bytes.assign(packets.begin(), packets.end());
    }
    REQUIRE_FALSE(bytes.empty());
    REQUIRE(bytes.size() % 188 == 0);
    for (std::size_t at = 0; at < bytes.size(); at += 188) {
        CHECK(bytes[at] == 0x47);
        CHECK(bytes[at + 1] == 0x1f);
    }
    session.stop();
    const auto requests = server.requests();
    CHECK(std::ranges::any_of(requests, [&](const auto& line) {
        return line == "SETUP " + server.origin() + "/?freq=546&bw=8&msys=dvbt2&plp=7&pids=all RTSP/1.0";
    }));
    CHECK(std::ranges::any_of(requests, [&](const auto& line) {
        return line == "PLAY " + server.origin() + "/stream=7 RTSP/1.0";
    }));
    CHECK(std::ranges::any_of(requests, [&](const auto& line) {
        return line == "TEARDOWN " + server.origin() + "/stream=7 RTSP/1.0";
    }));
}

TEST_CASE("An invalid SAT>IP source and out-of-range local tuner index refuse before opening a session")
{
    const auto carrier = domain::TerrestrialMultiplex(*domain::Frequency::from_hertz(546'000'000), 8'000'000, std::nullopt);
    testing::RecordingDiagnostics diagnostics;
    adapters::SatIpSession invalid("rtsp://127.0.0.1/?unexpected=1", 0, 1ms, diagnostics);
    CHECK_FALSE(invalid.present());
    const auto bad = invalid.start(carrier);
    REQUIRE_FALSE(bad);
    CHECK(bad.error() == application::TunerError::failed);
    testing::FakeSatIp server;
    REQUIRE(server.ready());
    adapters::SatIpSession out_of_range(server.origin(), 1, 1ms, diagnostics);
    CHECK_FALSE(out_of_range.present());
    adapters::SatIpSession extreme(server.origin(), (std::numeric_limits<std::size_t>::max)(), 1ms, diagnostics);
    CHECK_FALSE(extreme.present());
    const auto refused = out_of_range.start(carrier);
    REQUIRE_FALSE(refused);
    CHECK(refused.error() == application::TunerError::failed);
    CHECK_FALSE(extreme.start(carrier));
    CHECK(server.requests().empty());
}

TEST_CASE("SAT>IP inventory preserves a configuration refusal rather than reporting no devices", "[satip][inventory]")
{
    const adapters::SatIpBackend invalid(application::BackendRequest{std::make_shared<application::SilentDiagnostics>(), "rtsp://invalid/?bad=1", 10ms});
    const auto devices = invalid.inventory()->list();
    REQUIRE_FALSE(devices);
    CHECK(devices.error() == application::TunerError::failed);
}

TEST_CASE("SAT>IP client preserves its named tuning refusal and tells it", "[satip][wire]")
{
    testing::FakeSatIp server;
    REQUIRE(server.ready());
    testing::RecordingDiagnostics diagnostics;
    adapters::SatIpSession session(server.origin(), 0, 1200ms, diagnostics);
    const auto carrier = domain::TerrestrialMultiplex(*domain::Frequency::from_hertz(546'000'000), 8'000'000, *domain::Plp::from(7));
    server.busy(true);
    const auto refused = session.start(carrier);
    REQUIRE_FALSE(refused);
    CHECK(refused.error() == application::TunerError::busy);
    CHECK(diagnostics.count(application::DiagnosticLevel::info) >= 1);
    server.busy(false);
    REQUIRE(session.start(carrier));
    session.stop();
}

TEST_CASE("An unknown SAT>IP wire status reads as a failure and is reported at most once on the diagnostics port", "[satip][status]")
{
    testing::RecordingDiagnostics diagnostics;
    const adapters::SatIpStatus status;

    CHECK(status.tuner(QVN_SI_CANCELLED + 100, diagnostics) == application::TunerError::failed);
    CHECK(status.tuner(-1, diagnostics) == application::TunerError::failed);
    CHECK(status.tuner(QVN_SI_BUSY, diagnostics) == application::TunerError::busy);

    CHECK(diagnostics.count(application::DiagnosticLevel::warning, "satip.status") == 1);
}

TEST_CASE("A diagnostics port over a logger writes each level with its site and holds back what the logger does not take", "[satip][diagnostics]")
{
    std::ostringstream text;
    auto logger = std::make_shared<spdlog::logger>("bridge", std::make_shared<spdlog::sinks::ostream_sink_mt>(text));
    logger->set_formatter(std::make_unique<spdlog::pattern_formatter>("%l %v", spdlog::pattern_time_type::local, "\n"));
    logger->set_level(spdlog::level::info);
    const auto failures = std::make_shared<application::LogFailureCounter<>>();
    adapters::SpdlogDiagnostics diagnostics(logger, failures);

    CHECK_FALSE(diagnostics.enabled(application::DiagnosticLevel::trace));
    CHECK_FALSE(diagnostics.enabled(application::DiagnosticLevel::debug));
    CHECK(diagnostics.enabled(application::DiagnosticLevel::info));
    CHECK(diagnostics.enabled(application::DiagnosticLevel::warning));
    CHECK(diagnostics.enabled(application::DiagnosticLevel::error));
    diagnostics.debug("satip.session", "Not written {}.", 1);
    diagnostics.info("satip.session", "Written {}.", 2);
    diagnostics.warning("satip.session", "Written {}.", 3);
    diagnostics.error("satip.session", "Written {}.", 4);

    CHECK(text.str() == "info satip.session: Written 2.\nwarning satip.session: Written 3.\nerror satip.session: Written 4.\n");
    CHECK(failures->value() == 0);
}

TEST_CASE("A logger that throws costs a line and is counted, never an exception", "[satip][diagnostics]")
{
    const auto sink = std::make_shared<qvn::testing::RejectingLogSink>();
    auto logger = std::make_shared<spdlog::logger>("bridge", sink);
    logger->set_error_handler([](const std::string&) { throw std::runtime_error("the log failed"); });
    const auto failures = std::make_shared<application::LogFailureCounter<>>();
    adapters::SpdlogDiagnostics diagnostics(logger, failures);

    diagnostics.error("satip.session", "A line.");
    diagnostics.error("satip.session", "Another line.");

    CHECK(sink->attempts() == 2);
    CHECK(failures->value() == 2);
}

TEST_CASE("A diagnostics port over a logger keeps a bounded set of sites and refuses a missing logger or reporter", "[satip][diagnostics]")
{
    std::ostringstream text;
    auto logger = std::make_shared<spdlog::logger>("bridge", std::make_shared<spdlog::sinks::ostream_sink_mt>(text));
    logger->set_pattern("%v");
    const auto failures = std::make_shared<application::LogFailureCounter<>>();
    CHECK_THROWS_AS(adapters::SpdlogDiagnostics(nullptr, failures), std::invalid_argument);
    CHECK_THROWS_AS(adapters::SpdlogDiagnostics(logger, nullptr), std::invalid_argument);

    adapters::SpdlogDiagnostics diagnostics(logger, failures);
    for (std::size_t each = 0; each < adapters::SpdlogDiagnostics::maximum_sites + 20; ++each) {
        diagnostics.info(std::format("site.{}", each), "A line.");
    }

    CHECK(text.str().find("site.0: A line.") != std::string::npos);
    CHECK(text.str().find("site.1043: A line.") != std::string::npos);
    CHECK(failures->value() == 0);
}

TEST_CASE("One read of packets gives every frame that has already arrived", "[satip][wire]")
{
    testing::FakeSatIp server;
    REQUIRE(server.ready());
    testing::RecordingDiagnostics diagnostics;
    adapters::SatIpSession session(server.origin(), 0, 1200ms, diagnostics);
    const auto carrier = domain::TerrestrialMultiplex(*domain::Frequency::from_hertz(546'000'000), 8'000'000, *domain::Plp::from(7));
    server.burst(30);
    REQUIRE(session.start(carrier));
    REQUIRE(qvn::testing::eventually([&] { return server.frames_sent() >= 30; }, 10s));

    constexpr std::size_t one_frame = std::size_t{7} * 188;
    std::size_t largest = 0;
    // Sent frames may not have arrived yet.
    const bool batched = qvn::testing::eventually([&] {
        const auto packets = session.packets();
        CHECK(packets.size() % 188 == 0);
        largest = (std::max)(largest, packets.size());
        return largest > one_frame;
    }, 10s);

    CHECK(batched);
    session.stop();
}

TEST_CASE("A server that never answers the setup is a failure, not a lost device", "[satip][wire]")
{
    testing::FakeSatIp server;
    REQUIRE(server.ready());
    testing::RecordingDiagnostics diagnostics;
    adapters::SatIpSession session(server.origin(), 0, 400ms, diagnostics);
    const auto carrier = domain::TerrestrialMultiplex(*domain::Frequency::from_hertz(546'000'000), 8'000'000, *domain::Plp::from(7));
    server.mute_setup(true);

    const auto result = session.start(carrier);

    REQUIRE_FALSE(result);
    CHECK(result.error() == application::TunerError::failed);
    CHECK(diagnostics.count(application::DiagnosticLevel::warning, "satip.session") >= 1);
}

TEST_CASE("A server that says goodbye after the play ends the reception: no packets and a lost device", "[satip][wire]")
{
    testing::FakeSatIp server;
    REQUIRE(server.ready());
    testing::RecordingDiagnostics diagnostics;
    adapters::SatIpSession session(server.origin(), 0, 1200ms, diagnostics);
    const auto carrier = domain::TerrestrialMultiplex(*domain::Frequency::from_hertz(546'000'000), 8'000'000, *domain::Plp::from(7));
    REQUIRE(session.start(carrier));
    server.goodbye(true);

    const auto until = std::chrono::steady_clock::now() + 2s;
    auto reading = session.signal();
    while (reading && std::chrono::steady_clock::now() < until) {
        static_cast<void>(session.packets());
        reading = session.signal();
    }

    REQUIRE_FALSE(reading);
    CHECK(reading.error() == application::TunerError::gone);
    CHECK(session.packets().empty());
    session.stop();
}

TEST_CASE("The SAT>IP inventory names the server that answers and lists nothing for one that does not", "[satip][inventory]")
{
    const testing::FakeSatIp server;
    REQUIRE(server.ready());
    const adapters::SatIpBackend present(application::BackendRequest{std::make_shared<application::SilentDiagnostics>(), server.origin(), 1s});
    const adapters::SatIpBackend absent(application::BackendRequest{std::make_shared<application::SilentDiagnostics>(), "rtsp://127.0.0.1:1", 300ms});

    const auto found = present.inventory()->list();
    const auto missing = absent.inventory()->list();

    REQUIRE(found);
    REQUIRE(found->size() == 1);
    CHECK(found->front().name == "SAT>IP");
    REQUIRE(missing);
    CHECK(missing->empty());
}

TEST_CASE("A SAT>IP backend built with no multiplex decoder says so once and still makes its tuners", "[satip][backend]")
{
    const auto diagnostics = std::make_shared<testing::RecordingDiagnostics>();

    const adapters::SatIpBackend backend(application::BackendRequest{diagnostics, "rtsp://127.0.0.1", 10ms});

    CHECK(diagnostics->count(application::DiagnosticLevel::warning, "satip.backend") == 1);
    CHECK(backend.tuner(0) != nullptr);
}

TEST_CASE("The keep-alive pace is half the stated timeout, one second at least, and sixty seconds when none is stated", "[satip][keepalive]")
{
    const std::vector<std::pair<unsigned, std::chrono::seconds>> table{
        {0, 30s}, {1, 1s}, {2, 1s}, {3, 1s}, {4, 2s}, {30, 15s}, {61, 30s}, {(std::numeric_limits<unsigned>::max)(), std::chrono::seconds((std::numeric_limits<unsigned>::max)() / 2)}};

    for (const auto& [stated, expected] : table) {
        CHECK(adapters::KeepalivePace(stated).period() == expected);
    }
}

TEST_CASE("A playing session sends OPTIONS only once its pace has passed and then waits a whole pace again", "[satip][wire][keepalive]")
{
    testing::FakeSatIp server;
    REQUIRE(server.ready());
    server.session_timeout(2);
    testing::RecordingDiagnostics diagnostics;
    adapters::SatIpSession session(server.origin(), 0, 1200ms, diagnostics);
    const auto carrier = domain::TerrestrialMultiplex(*domain::Frequency::from_hertz(546'000'000), 8'000'000, std::nullopt);
    REQUIRE(session.start(carrier));

    static_cast<void>(session.signal());
    CHECK(server.options_requests() == 0);
    REQUIRE(testing::eventually([&] {
        static_cast<void>(session.signal());
        return server.options_requests() == 1;
    }));
    static_cast<void>(session.signal());

    const auto played = server.arrivals("PLAY ");
    const auto kept = server.arrivals("OPTIONS ");
    REQUIRE(played.size() == 1);
    REQUIRE(kept.size() == 1);
    CHECK(kept.front() - played.front() >= 1s);
    session.stop();
}

TEST_CASE("A server that states no session timeout gets no OPTIONS in the first seconds, and the session reads it as still alive", "[satip][wire][keepalive]")
{
    testing::FakeSatIp server;
    REQUIRE(server.ready());
    server.omit_session_timeout(true);
    testing::RecordingDiagnostics diagnostics;
    adapters::SatIpSession session(server.origin(), 0, 1200ms, diagnostics);
    const auto carrier = domain::TerrestrialMultiplex(*domain::Frequency::from_hertz(546'000'000), 8'000'000, std::nullopt);
    REQUIRE(session.start(carrier));

    REQUIRE(session.signal());
    CHECK(server.options_requests() == 0);
    session.stop();
    CHECK_FALSE(session.signal());
}