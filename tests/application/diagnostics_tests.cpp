#include <format>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "../support/recording_diagnostics.hpp"

using namespace qvn::application;
using qvn::testing::RecordingDiagnostics;

namespace {

/// @brief A value whose formatting fails, to show that a line is lost and never thrown.
struct Unprintable {};

} // namespace

template <>
struct std::formatter<Unprintable> {
    constexpr auto parse(std::format_parse_context& context) { return context.begin(); }
    auto format(const Unprintable&, std::format_context&) const -> std::format_context::iterator
    {
        throw std::runtime_error("cannot format");
    }
};

TEST_CASE("Each level writes its own line with the site and the formatted text", "[application][diagnostics]")
{
    RecordingDiagnostics log;

    log.trace("a.trace", "step {}", 1);
    log.debug("a.debug", "{} of {}", 2, 3);
    log.info("a.info", "{}", std::string("text"));
    log.warning("a.warning", "no values");
    log.error("a.error", "{:04x}", 255u);

    const auto lines = log.lines();
    REQUIRE(lines.size() == 5);
    CHECK(lines[0].level == DiagnosticLevel::trace);
    CHECK(lines[0].site == "a.trace");
    CHECK(lines[0].message == "step 1");
    CHECK(lines[1].message == "2 of 3");
    CHECK(lines[2].level == DiagnosticLevel::info);
    CHECK(lines[2].message == "text");
    CHECK(lines[3].level == DiagnosticLevel::warning);
    CHECK(lines[3].message == "no values");
    CHECK(lines[4].level == DiagnosticLevel::error);
    CHECK(lines[4].message == "00ff");
    CHECK(log.lost() == 0);
}

TEST_CASE("A message that cannot be formatted is counted as lost and never thrown", "[application][diagnostics]")
{
    RecordingDiagnostics log;

    CHECK_NOTHROW(log.warning("a.lost", "value {}", Unprintable{}));
    log.info("a.kept", "after");

    CHECK(log.lost() == 1);
    CHECK(log.count(DiagnosticLevel::warning) == 0);
    CHECK(log.count(DiagnosticLevel::info, "a.kept") == 1);
}

TEST_CASE("An lvalue, a temporary and a view all format the same way", "[application][diagnostics]")
{
    RecordingDiagnostics log;
    const std::string held = "held";
    std::string moved = "moved";

    log.debug("a.kinds", "{}|{}|{}|{}", held, moved, std::string_view("view"), std::string("temporary"));

    CHECK(log.last_message("a.kinds") == "held|moved|view|temporary");
}

TEST_CASE("The names of the levels are the ones the sinks print", "[application][diagnostics]")
{
    CHECK(name_of(DiagnosticLevel::trace) == "trace");
    CHECK(name_of(DiagnosticLevel::debug) == "debug");
    CHECK(name_of(DiagnosticLevel::info) == "info");
    CHECK(name_of(DiagnosticLevel::warning) == "warning");
    CHECK(name_of(DiagnosticLevel::error) == "error");
}

TEST_CASE("Several threads writing at once lose no line and mix none", "[application][diagnostics]")
{
    RecordingDiagnostics log;
    std::vector<std::thread> threads;
    for (int each = 0; each < 6; ++each) {
        threads.emplace_back([&log, each] {
            for (int at = 0; at < 200; ++at) { log.info("a.threads", "{}:{}", each, at); }
        });
    }
    for (auto& thread : threads) { thread.join(); }

    const auto lines = log.lines();
    CHECK(lines.size() == 1200);
    CHECK(log.dropped() == 0);
    for (const auto& line : lines) { CHECK(line.message.find(':') != std::string::npos); }
}
