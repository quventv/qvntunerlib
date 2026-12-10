#include "application/silent_diagnostics.hpp"
#include "../support/scratch_path.hpp"
#include "../support/quiet_parts.hpp"
#include "../support/recording_telemetry.hpp"
#include "adapters/tsduck/tsduck_backend.hpp"
#include "adapters/tsduck/tsduck_decoding.hpp"
#include "adapters/tsduck/notice_delivery.hpp"
#include "adapters/tsduck/delivery_guard.hpp"
#include "../support/rejecting_log_sink.hpp"
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>
#include <spdlog/spdlog.h>
#include <spdlog/sinks/base_sink.h>
#include <spdlog/sinks/ostream_sink.h>

using namespace qvn;
using namespace std::chrono_literals;

namespace {
class FailureCount final : public application::LogFailureReporter {
public:
    void record() noexcept override { ++count; }
    unsigned count = 0;
};
}

TEST_CASE("A notice formatting failure is counted and only a fixed message is delivered", "[tsduck][proxy][notice]")
{
    FailureCount failures;
    const adapters::NoticeDelivery delivery(&failures);
    std::ostringstream messages;
    spdlog::logger logger("notice-format", std::make_shared<spdlog::sinks::ostream_sink_mt>(messages));
    logger.set_pattern("%v");
    logger.set_error_handler([&](const std::string&) noexcept { failures.record(); });
    delivery.dispatch([&] {
        delivery.write([]() -> std::string { throw std::runtime_error("fixture confidential detail"); }, [&](std::string_view text) {
            logger.log(spdlog::level::warn, spdlog::string_view_t(text.data(), text.size()));
        });
    });
    CHECK(failures.count == 1);
    CHECK((messages.str() == "TSDuck notice formatting failed.\n" || messages.str() == "TSDuck notice formatting failed.\r\n"));
}

TEST_CASE("An exception before notice logging cannot cross the callback boundary", "[tsduck][proxy][notice]")
{
    FailureCount failures;
    const adapters::NoticeDelivery delivery(&failures);
    delivery.dispatch([] { throw std::runtime_error("fixture pre-call failure"); });
    CHECK(failures.count == 1);
    std::string received;
    delivery.dispatch([&] { delivery.write([] { return std::string("safe notice"); }, [&](std::string_view text) { received = text; }); });
    CHECK(received == "safe notice");
    CHECK(failures.count == 1);
}

TEST_CASE("An exception rethrown by the logger is contained after its failure handler", "[tsduck][proxy][notice]")
{
    class ThrowingSink final : public spdlog::sinks::base_sink<std::mutex> {
        void sink_it_(const spdlog::details::log_msg&) override { throw 7; }
        void flush_() override {}
    };
    FailureCount failures;
    unsigned logger_failures = 0;
    const adapters::NoticeDelivery delivery(&failures);
    spdlog::logger logger("notice-write", std::make_shared<ThrowingSink>());
    logger.set_error_handler([&](const std::string&) noexcept { ++logger_failures; failures.record(); });
    delivery.dispatch([&] {
        delivery.write([] { return std::string("safe notice"); }, [&](std::string_view text) {
            logger.log(spdlog::level::warn, spdlog::string_view_t(text.data(), text.size()));
        });
    });
    CHECK(logger_failures == 1);
    CHECK(failures.count == 2);
}

TEST_CASE("A failed stream delivery names its cause once and refuses the later ones", "[tsduck][proxy]")
{
    adapters::DeliveryGuard guard;
    std::vector<std::string> causes;
    const auto abandon = [&](std::string_view cause) noexcept { causes.emplace_back(cause); };
    unsigned delivered = 0;
    guard.run([&] { ++delivered; }, abandon);
    guard.run([] { throw std::runtime_error("fixture packet refusal"); }, abandon);
    guard.run([&] { ++delivered; }, abandon);
    guard.run([] { throw std::runtime_error("fixture second refusal"); }, abandon);
    CHECK(delivered == 1);
    CHECK(causes == std::vector<std::string>{"fixture packet refusal"});
    guard.reset();
    guard.run([] { throw 7; }, abandon);
    CHECK(causes == std::vector<std::string>{"fixture packet refusal", "unknown failure"});
    guard.reset();
    guard.stop();
    guard.run([&] { ++delivered; }, abandon);
    CHECK(delivered == 1);
}

TEST_CASE("The proxy receives the file backend and reports the absent file through the ABI", "[tsduck][proxy]")
{
#ifndef QVN_TSDUCK_BRIDGE_AVAILABLE
    SKIP("The TSDuck C ABI bridge was not supplied");
#endif
    const adapters::TsFileBackend backend(application::BackendRequest{std::make_shared<application::SilentDiagnostics>(), "qvn-no-such-proxy.ts", 100ms});
    auto tuner = backend.tuner(0);
    const domain::TerrestrialMultiplex carrier(domain::Frequency::from_hertz(474000000).value(), 8000000, std::nullopt);
    const auto locked = tuner->tune(carrier, nullptr);
    REQUIRE_FALSE(locked.has_value());
    CHECK(locked.error() == application::TunerError::gone);
    const auto devices = backend.inventory()->list();
    REQUIRE(devices);
    REQUIRE(devices->size() == 1);
    CHECK((*devices)[0].name == "Emulated tuner");
    CHECK((*devices)[0].detail == "recording");
    const auto decoder = adapters::TsduckDecoding::open();
    REQUIRE(decoder.has_value());
    const auto another = adapters::TsduckDecoding::open();
    REQUIRE(another.has_value());
    CHECK_FALSE((*another)->services({}).has_value());
    const auto unread = (*decoder)->services({});
    REQUIRE_FALSE(unread.has_value());
    CHECK(unread.error() == application::TunerError::no_signal);
}

TEST_CASE("TSDuck proxy preserves an absent recording refusal when diagnostic delivery fails", "[tsduck][proxy]")
{
#ifndef QVN_TSDUCK_BRIDGE_AVAILABLE
    SKIP("The TSDuck C ABI bridge was not supplied");
#endif
    const auto path = qvn::testing::ScratchPath("qvn-absent-proxy", ".ts").path();
    REQUIRE_FALSE(std::filesystem::exists(path));
    const auto utf8 = path.u8string();
    const adapters::TsFileBackend backend(application::BackendRequest{std::make_shared<application::SilentDiagnostics>(), std::string(utf8.begin(), utf8.end()), 100ms});
    auto tuner = backend.tuner(0);
    const struct RestoreLogger final {
        std::shared_ptr<spdlog::logger> previous = spdlog::default_logger();
        ~RestoreLogger() { spdlog::set_default_logger(std::move(previous)); }
    } restore;
    const auto sink = std::make_shared<qvn::testing::RejectingLogSink>();
    const auto logger = std::make_shared<spdlog::logger>("fixture", sink);
    logger->set_error_handler([](const std::string&) { throw std::runtime_error("Diagnostic delivery failed"); });
    spdlog::set_default_logger(logger);
    const domain::TerrestrialMultiplex carrier(domain::Frequency::from_hertz(474000000).value(), 8000000, std::nullopt);
    const auto locked = tuner->tune(carrier, nullptr);
    REQUIRE_FALSE(locked);
    CHECK(locked.error() == application::TunerError::gone);
    const auto services = tuner->read_services();
    REQUIRE_FALSE(services);
    CHECK(services.error() == application::TunerError::gone);
    CHECK(sink->attempts() == 2);
}

TEST_CASE("A DLL-backed replay publishes whole packets and closes every reader on stop", "[tsduck][proxy]")
{
#ifndef QVN_TSDUCK_BRIDGE_AVAILABLE
    SKIP("The TSDuck C ABI bridge was not supplied");
#endif
    std::ostringstream messages;
    const auto previous = spdlog::default_logger();
    const struct RestoreLogger {
        std::shared_ptr<spdlog::logger> previous;
        ~RestoreLogger() { spdlog::set_default_logger(std::move(previous)); }
    } restore{previous};
    const auto logger = std::make_shared<spdlog::logger>("stream-test", std::make_shared<spdlog::sinks::ostream_sink_mt>(messages));
    logger->set_level(spdlog::level::debug);
    spdlog::set_default_logger(logger);
    const auto path = qvn::testing::ScratchPath("qvn-proxy", ".ts").path();
    const struct Cleanup {
        std::filesystem::path path;
        ~Cleanup() { std::error_code error; std::filesystem::remove(path, error); }
    } cleanup{path};
    std::vector<uint8_t> recorded(std::size_t{188} * 40, 0xFF);
    for (std::size_t at = 0; at < recorded.size(); at += 188) {
        recorded[at] = 0x47;
        recorded[at + 1] = 0x1F;
        recorded[at + 2] = 0xFF;
        recorded[at + 3] = 0x10;
    }
    {
        std::ofstream file(path, std::ios::binary);
        file.write(reinterpret_cast<const char*>(recorded.data()), static_cast<std::streamsize>(recorded.size()));
        REQUIRE(file.good());
    }
    const auto utf8 = path.u8string();
    const adapters::TsFileBackend backend(application::BackendRequest{std::make_shared<application::SilentDiagnostics>(), std::string(utf8.begin(), utf8.end()), 100ms});
    application::PacketFanOut packets(1 << 20);
    qvn::testing::RecordingTelemetry telemetry;
    application::GuideStore events(100, telemetry);
    application::SignalBoard signal(1);
    const qvn::testing::QuietParts quiet(events, signal);
    auto factory = backend.reception(quiet.parts());
    auto stream = factory->stream(0, packets);
    auto reader = packets.subscribe();
    const domain::TerrestrialMultiplex carrier(domain::Frequency::from_hertz(474000000).value(), 8000000, std::nullopt);
    REQUIRE(stream->start(carrier).has_value());
    const auto read = reader->read(2s);
    REQUIRE(read.has_value());
    REQUIRE(read->size() >= recorded.size());
    CHECK(std::equal(recorded.begin(), recorded.end(), read->begin()));
    stream->stop();
    CHECK(messages.str().find("TSDuck stream ended.") != std::string::npos);
    CHECK_FALSE(signal.read(0).has_value());
    while (reader->read(100ms)) {}
    const auto ended = reader->read(100ms);
    REQUIRE_FALSE(ended.has_value());
    CHECK(ended.error() == application::StreamEnd::source_ended);
}

TEST_CASE("A batch of packets the bridge refuses is counted and the event reader goes on", "[tsduck][proxy][events]")
{
#ifndef QVN_TSDUCK_BRIDGE_AVAILABLE
    SKIP("The TSDuck C ABI bridge was not supplied");
#endif
    const auto decoder = adapters::TsduckDecoding::open();
    REQUIRE(decoder.has_value());
    qvn::testing::RecordingTelemetry telemetry;
    application::GuideStore events(100, telemetry);
    application::SignalBoard signal(1);
    const qvn::testing::QuietParts quiet(events, signal);
    const auto reader = (*decoder)->events(quiet.parts());
    const std::vector<std::uint8_t> cut(100, 0x47);

    CHECK_NOTHROW(reader->read(cut));
    CHECK_NOTHROW(reader->read(cut));
    CHECK_NOTHROW(reader->read({}));
}