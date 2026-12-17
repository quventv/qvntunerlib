#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <limits>
#include <memory>
#include <mutex>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <spdlog/formatter.h>
#include <spdlog/logger.h>
#include <spdlog/sinks/base_sink.h>
#include <spdlog/sinks/ostream_sink.h>
#include <spdlog/sinks/rotating_file_sink.h>

#include "application/log_failure_counter.hpp"
#include "host/logger_telemetry.hpp"
#include "host/repeat_log_sink.hpp"
#include "scratch_path.hpp"

using qvn::host::RepeatGate;
using qvn::host::RepeatLogSink;
using spdlog::details::log_msg;
using namespace std::chrono_literals;

namespace {

/// @brief A sink whose every write throws, and every flush when it is given a thrower for it.
class ThrowingSink final : public spdlog::sinks::base_sink<std::mutex> {
public:
    /// @brief Takes what a write and a flush do.
    /// @param on_write Throws from a write.
    /// @param on_flush Throws from a flush; empty for a flush that succeeds.
    explicit ThrowingSink(std::function<void()> on_write, std::function<void()> on_flush = {})
        : on_write_(std::move(on_write)), on_flush_(std::move(on_flush))
    {
    }

private:
    /// @inheritdoc
    void sink_it_(const log_msg&) override { on_write_(); }
    /// @inheritdoc
    void flush_() override
    {
        if (on_flush_) { on_flush_(); }
    }

    /// @brief Throws from a write.
    std::function<void()> on_write_;
    /// @brief Throws from a flush, or is empty.
    std::function<void()> on_flush_;
};

} // namespace

TEST_CASE("Repeat allowances are independent by source and severity and monotonic", "[host][logging]")
{
    RepeatGate gate;
    const RepeatGate::Clock::time_point start(100s);
    const log_msg first({"site.cpp", 12, "first"}, "host", spdlog::level::warn, "warning one");
    const log_msg other_text({"site.cpp", 12, "first"}, "host", spdlog::level::warn, "different warning value");
    for (unsigned i = 0; i < RepeatGate::limit; ++i) { CHECK(gate.allow(first, start)); }
    CHECK_FALSE(gate.allow(other_text, start + 59s));
    CHECK_FALSE(gate.allow(other_text, start - 5s));
    CHECK(gate.allow(log_msg({"site.cpp", 13, "second"}, "host", spdlog::level::warn, "another site"), start));
    CHECK(gate.allow(log_msg({"site.cpp", 12, "first"}, "host", spdlog::level::err, "error"), start));
    CHECK(gate.allow(other_text, start + 60s));
    CHECK(gate.allow(other_text, start + 24h));
    RepeatGate extremes;
    for (unsigned i = 0; i < RepeatGate::limit; ++i) { CHECK(extremes.allow(first, RepeatGate::Clock::time_point::min())); }
    CHECK_FALSE(extremes.allow(first, RepeatGate::Clock::time_point::min()));
    CHECK(extremes.allow(first, RepeatGate::Clock::time_point::max()));
}

TEST_CASE("Unlocated logs cannot bypass the cap by changing text or creating unlimited sites", "[host][logging]")
{
    RepeatGate gate;
    const auto now = RepeatGate::Clock::time_point(1s);
    for (unsigned i = 0; i < RepeatGate::limit; ++i) { CHECK(gate.allow(log_msg("host", spdlog::level::warn, "one"), now)); }
    CHECK_FALSE(gate.allow(log_msg("host", spdlog::level::warn, "another"), now));
    CHECK(gate.allow(log_msg("different", spdlog::level::warn, "another"), now));
    RepeatGate bounded;
    for (std::size_t i = 0; i < RepeatGate::maximum_sites; ++i) {
        CHECK(bounded.allow(log_msg({"fixture.cpp", static_cast<int>(i + 1), "sample"}, "host", spdlog::level::info, "msg"), now));
    }
    for (unsigned i = 0; i < RepeatGate::limit; ++i) {
        CHECK(bounded.allow(log_msg({"new.cpp", static_cast<int>(i + 1), "sample"}, "host", spdlog::level::info, "msg"), now));
    }
    CHECK_FALSE(bounded.allow(log_msg({"new.cpp", 999, "sample"}, "host", spdlog::level::info, "msg"), now));
}

TEST_CASE("The concurrent sink forwards only five messages at one site and removes injected line breaks", "[host][logging]")
{
    std::ostringstream output;
    auto sink = std::make_shared<RepeatLogSink>(std::vector<spdlog::sink_ptr>{std::make_shared<spdlog::sinks::ostream_sink_mt>(output)});
    spdlog::logger logger("fixture", sink);
    logger.set_pattern("%v");
    {
        std::vector<std::jthread> writers;
        for (int id = 0; id < 8; ++id) {
            writers.emplace_back([&, id] {
                for (int at = 0; at < 100; ++at) {
                    logger.log(spdlog::source_loc("fixture.cpp", 20, "write"), spdlog::level::warn, "message {}\ninjected {}", id, at);
                }
            });
        }
    }
    const auto text = output.str();
    CHECK(std::ranges::count(text, '\n') == RepeatGate::limit);
    CHECK(text.find("\ninjected") == std::string::npos);
    logger.log(spdlog::source_loc("fixture.cpp", 21, "write"), spdlog::level::err, "{}", std::string(RepeatLogSink::maximum_payload_bytes * 2, 'x'));
    const auto bounded = output.str();
    const auto last = bounded.rfind('\n', bounded.size() - 2);
    REQUIRE(last != std::string::npos);
    const auto terminator = bounded.size() >= 2 && bounded[bounded.size() - 2] == '\r' ? 2u : 1u;
    CHECK(bounded.size() - last - 1 - terminator == RepeatLogSink::maximum_payload_bytes);
}

TEST_CASE("Log truncation preserves complete Unicode characters at the exact byte boundary", "[host][logging]")
{
    constexpr auto limit = RepeatLogSink::maximum_payload_bytes;
    std::ostringstream output;
    auto sink = std::make_shared<RepeatLogSink>(std::vector<spdlog::sink_ptr>{std::make_shared<spdlog::sinks::ostream_sink_mt>(output)});
    spdlog::logger logger("fixture", sink);
    logger.set_pattern("%v");
    const std::string complete = std::string(limit - 2, 'x') + "\xC3\xA8";
    const std::string incomplete = std::string(limit - 1, 'y');
    logger.log(spdlog::source_loc("fixture.cpp", 30, "write"), spdlog::level::info, "{}", complete + "Z");
    logger.log(spdlog::source_loc("fixture.cpp", 31, "write"), spdlog::level::info, "{}", incomplete + "\xC3\xA8");
    logger.log(spdlog::source_loc("fixture.cpp", 32, "write"), spdlog::level::info, "{}", "Caff\xE8");
    std::istringstream lines(output.str());
    std::string first, second, third;
    REQUIRE(std::getline(lines, first));
    REQUIRE(std::getline(lines, second));
    REQUIRE(std::getline(lines, third));
    if (first.ends_with('\r')) { first.pop_back(); }
    if (second.ends_with('\r')) { second.pop_back(); }
    if (third.ends_with('\r')) { third.pop_back(); }
    CHECK(first == complete);
    CHECK(second == incomplete);
    CHECK(third == "Caff\xEF\xBF\xBD");
}

TEST_CASE("Rotating file output is bounded even if producers supply oversized log messages", "[host][logging]")
{
    namespace fs = std::filesystem;
    const auto folder = qvn::testing::ScratchPath("qvn-log").path();
    REQUIRE(fs::create_directory(folder));
    constexpr std::size_t size = 5 * 1024 * 1024;
    constexpr std::size_t archives = 3;
    {
        auto rotation = std::make_shared<spdlog::sinks::rotating_file_sink_mt>((folder / "qvntuner.log").string(), size, archives);
        auto sink = std::make_shared<RepeatLogSink>(std::vector<spdlog::sink_ptr>{rotation});
        spdlog::logger logger("fixture", sink);
        logger.set_pattern("%v");
        const std::string payload(RepeatLogSink::maximum_payload_bytes * 2, 'x');
        const auto messages = static_cast<int>((size / RepeatLogSink::maximum_payload_bytes + 2) * (archives + 2));
        for (int at = 1; at <= messages; ++at) {
            logger.log(spdlog::source_loc("fixture.cpp", at, "write"), spdlog::level::warn, "{}", payload);
        }
        logger.flush();
    }
    std::size_t files = 0;
    std::uintmax_t bytes = 0;
    for (const auto& file : fs::directory_iterator(folder)) {
        ++files;
        CHECK(file.file_size() <= size);
        bytes += file.file_size();
    }
    CHECK(files == archives + 1);
    CHECK(bytes <= size * (archives + 1));
    fs::remove_all(folder);
}

TEST_CASE("Renewed source windows report their suppressed messages exactly once", "[host][logging]")
{
    auto now = RepeatGate::Clock::time_point(10s);
    std::ostringstream output;
    auto capped = std::make_shared<RepeatLogSink>(std::vector<spdlog::sink_ptr>{std::make_shared<spdlog::sinks::ostream_sink_mt>(output)}, [&] { return now; });
    spdlog::logger logger("fixture", capped);
    logger.set_pattern("%v");
    const spdlog::source_loc site("fixture.cpp", 40, "warn");
    for (int i = 0; i < 1005; ++i) { logger.log(site, spdlog::level::warn, "condition"); }
    CHECK(output.str().find("suppressed") == std::string::npos);
    now += 60s;
    logger.log(site, spdlog::level::warn, "condition");
    logger.log(site, spdlog::level::warn, "again");
    const auto written = output.str();
    const auto notice = written.find("condition (1000 similar suppressed)");
    REQUIRE(notice != std::string::npos);
    CHECK(written.find("similar suppressed", notice + 35) == std::string::npos);
    CHECK(std::ranges::count(written, '\n') == 7);
}

TEST_CASE("Logger failures increment the counter without propagating and it saturates under replay", "[host][logging]")
{
    qvn::application::LogFailureCounter<> counter;
    spdlog::logger logger("failure-fixture", std::make_shared<ThrowingSink>([] { throw std::runtime_error("fixture confidential diagnostic"); }));
    logger.set_error_handler([&](const std::string&) noexcept { counter.record(); });
    CHECK_NOTHROW(logger.warn("one failed sink"));
    CHECK(counter.value() == 1);
    std::vector<std::jthread> producers;
    for (unsigned worker = 0; worker < 4; ++worker) {
        producers.emplace_back([&] { for (unsigned event = 0; event < 100; ++event) { counter.record(); } });
    }
    producers.clear();
    CHECK(counter.value() == 401);
    qvn::application::LogFailureCounter<std::uint8_t> saturated;
    for (unsigned event = 0; event < 300; ++event) { saturated.record(); }
    CHECK(saturated.value() == (std::numeric_limits<std::uint8_t>::max)());
    saturated.record();
    CHECK(saturated.value() == (std::numeric_limits<std::uint8_t>::max)());
}

TEST_CASE("Application telemetry contains an exception escaping the logger", "[host][logging]")
{
    auto counter = std::make_shared<qvn::application::LogFailureCounter<>>();
    auto logger = std::make_shared<spdlog::logger>("fixture", std::make_shared<ThrowingSink>([] { throw 7; }));
    logger->set_error_handler([](const std::string&) noexcept {});
    CHECK_THROWS_AS(qvn::host::LoggerTelemetry(nullptr, counter), std::invalid_argument);
    CHECK_THROWS_AS(qvn::host::LoggerTelemetry(logger, nullptr), std::invalid_argument);
    qvn::host::LoggerTelemetry telemetry(logger, counter);
    CHECK_NOTHROW(telemetry.report(qvn::application::TelemetryLevel::warning, "scan.persistence", "fixture"));
    CHECK(counter->value() == 1);
}

TEST_CASE("A failed log output does not suppress other configured outputs", "[host][logging]")
{
    std::ostringstream output;
    auto surviving = std::make_shared<spdlog::sinks::ostream_sink_mt>(output);
    auto failed = std::make_shared<ThrowingSink>([] { throw std::runtime_error("fixture"); }, [] { throw std::runtime_error("fixture flush"); });
    auto capped = std::make_shared<RepeatLogSink>(std::vector<spdlog::sink_ptr>{failed, surviving});
    spdlog::logger logger("fixture", capped);
    qvn::application::LogFailureCounter<> failures;
    logger.set_error_handler([&](const std::string&) noexcept { failures.record(); });
    logger.set_pattern("%v");
    logger.warn("condition remains visible");
    CHECK(output.str().find("condition remains visible") != std::string::npos);
    CHECK(failures.value() == 1);
    logger.flush();
    CHECK(failures.value() == 2);
    CHECK_THROWS_AS(RepeatLogSink({surviving}, {}), std::invalid_argument);
}
