#include <atomic>
#include <chrono>
#include <cstddef>
#include <filesystem>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <spdlog/logger.h>
#include <spdlog/sinks/null_sink.h>

#include "../support/discard.hpp"
#include "../support/present.hpp"
#include "application/log_failure_counter.hpp"
#include "fake_backend.hpp"
#include "host/owned_cached_probe.hpp"
#include "host/owned_quirked_probe.hpp"
#include "host/session_opener.hpp"
#include "precondition_trap.hpp"
#include "scratch_path.hpp"

using namespace qvn;
using qvntuner::Error;

namespace {

/// @brief Keeps the lines the library writes.
class RecordingSink final : public qvntuner::LogSink {
public:
    /// @inheritdoc
    void write(Level level, std::string_view message) noexcept override
    {
        const std::scoped_lock lock(mutex);
        lines.emplace_back(level, std::string(message));
    }

    /// @brief Guards the lines.
    std::mutex mutex;
    /// @brief The lines, in order.
    std::vector<std::pair<Level, std::string>> lines;
};

/// @brief A catalogue of four backends: one that opens, one with no tuner, one that is never made and one whose making throws.
struct Fixture {
    /// @brief Adds the four backends to the catalogue.
    Fixture()
    {
        catalogue.add("fake", [this](const application::BackendRequest& request) {
            ++made;
            source = request.source;
            wait = request.lock_wait;
            return std::make_unique<testing::FakeBackend>(1, state);
        });
        catalogue.add("empty", [this](const application::BackendRequest&) {
            ++made;
            return std::make_unique<testing::FakeBackend>(0, state);
        });
        catalogue.add("none", [this](const application::BackendRequest&) {
            ++made;
            return std::unique_ptr<application::TunerBackend>();
        });
        catalogue.add("throws", [](const application::BackendRequest&) -> std::unique_ptr<application::TunerBackend> {
            throw std::runtime_error("The library of the backend is missing.");
        });
    }

    /// @brief Makes an opener over the catalogue.
    /// @return The opener.
    [[nodiscard]] host::SessionOpener opener() const { return host::SessionOpener(catalogue, nullptr); }
    /// @brief Makes an opener over a catalogue that lacks a backend of the build.
    /// @return The opener.
    [[nodiscard]] host::SessionOpener partial_opener() const
    {
        auto partial = catalogue;
        static_cast<void>(partial.record_absence("tsduck", "TSDuck bridge: unavailable, expected 3; Win32 error 126"));
        return host::SessionOpener(std::move(partial), nullptr);
    }

    /// @brief The state the fake backends share.
    std::shared_ptr<testing::FakeBackendState> state = std::make_shared<testing::FakeBackendState>();
    /// @brief The catalogue.
    session::BackendCatalogue catalogue;
    /// @brief How many backends were made.
    std::atomic<int> made{0};
    /// @brief The source the last backend was told.
    std::string source;
    /// @brief The wait the last backend was told.
    std::chrono::milliseconds wait{};
};

/// @brief Makes options that name a backend.
/// @param backend The name.
/// @return The options.
qvntuner::Options options_for(std::string backend)
{
    qvntuner::Options options;
    options.backend = std::move(backend);
    return options;
}

/// @brief What a host brings, with a log that writes nowhere and the compiled plan table.
/// @return The parts.
host::HostParts host_parts()
{
    host::HostParts parts;
    parts.failures = std::make_shared<application::LogFailureCounter<>>();
    parts.log = std::make_shared<spdlog::logger>("opener-test", std::make_shared<spdlog::sinks::null_sink_mt>());
    parts.plans = std::make_shared<const application::BandPlanRegistry>(application::BandPlanRegistry::embedded());
    return parts;
}

} // namespace

TEST_CASE("A name the catalogue holds opens a session over its backend, told the source and the wait", "[host][opener]")
{
    Fixture fixture;
    auto options = options_for("fake");
    options.source = "/dev/dvb/adapter0";
    options.lock_wait = std::chrono::seconds(3);

    const auto session = fixture.opener().open(options);

    REQUIRE(session);
    CHECK(fixture.made == 1);
    CHECK(fixture.source == "/dev/dvb/adapter0");
    CHECK(fixture.wait == std::chrono::seconds(3));
    CHECK(session->channels().empty());
    CHECK(session->lineup_origin() == qvntuner::LineupOrigin::empty);
}

TEST_CASE("A name the catalogue does not hold is unknown_backend, and no backend is made", "[host][opener]")
{
    Fixture fixture;

    for (const char* name : {"tsduck", "", "FAKE", "fake ", "fak"}) {
        INFO(name);
        const auto session = fixture.opener().open(options_for(name));
        REQUIRE_FALSE(session);
        CHECK(session.error() == Error::unknown_backend);
    }
    CHECK(fixture.made == 0);
}

TEST_CASE("An option out of range is refused before a backend is made", "[host][opener]")
{
    Fixture fixture;

    for (const auto wait : {std::chrono::milliseconds(0), std::chrono::milliseconds(-5), std::chrono::milliseconds(60'001)}) {
        auto options = options_for("fake");
        options.lock_wait = wait;
        const auto session = fixture.opener().open(options);
        REQUIRE_FALSE(session);
        CHECK(session.error() == Error::invalid_option);
    }
    CHECK(fixture.made == 0);
}

TEST_CASE("A backend that is not made, or has no tuner, is backend_unavailable", "[host][opener]")
{
    Fixture fixture;

    for (const char* name : {"none", "empty"}) {
        INFO(name);
        const auto session = fixture.opener().open(options_for(name));
        REQUIRE_FALSE(session);
        CHECK(session.error() == Error::backend_unavailable);
    }
    CHECK(fixture.made == 2);
}

TEST_CASE("A plan table that does not parse is refused before a backend is made, and a plan the table lacks after it", "[host][opener]")
{
    Fixture fixture;
    auto broken = options_for("fake");
    broken.plan_table = "broken";
    auto missing = options_for("fake");
    missing.plan = "mars";

    CHECK(fixture.opener().open(broken).error() == Error::invalid_plan_table);
    CHECK(fixture.made == 0);
    CHECK(fixture.opener().open(missing).error() == Error::unknown_plan);
}

TEST_CASE("A plan table over the limit of bytes is refused before a backend is made", "[host][opener]")
{
    const Fixture fixture;
    auto oversized = options_for("fake");
    oversized.plan_table = std::string(application::BandPlanRegistry::max_text_bytes + 1, '#');

    const auto opened = fixture.opener().open(oversized);

    REQUIRE_FALSE(opened);
    CHECK(opened.error() == Error::invalid_plan_table);
    CHECK(fixture.made == 0);
}

TEST_CASE("The lines of the session reach the sink of the caller", "[host][opener]")
{
    const Fixture fixture;
    auto options = options_for("fake");
    const auto sink = std::make_shared<RecordingSink>();
    options.log = sink;

    const auto session = fixture.opener().open(options);

    REQUIRE(session);
    const std::scoped_lock lock(sink->mutex);
    REQUIRE_FALSE(sink->lines.empty());
    bool opened = false;
    for (const auto& [level, text] : sink->lines) { opened = opened || (level == qvntuner::LogSink::Level::info && text.contains("A session is open")); }
    CHECK(opened);
}

TEST_CASE("The data folder is not made before something is kept, and each open makes a session of its own", "[host][opener]")
{
    const Fixture fixture;
    const testing::ScratchPath folder("qvn-session-opener");
    auto options = options_for("fake");
    options.data_folder = folder.path().string();

    const auto first = fixture.opener().open(options);
    const auto second = fixture.opener().open(options);

    CHECK(first.has_value());
    CHECK(second.has_value());
    CHECK_FALSE(std::filesystem::exists(folder.path()));
    CHECK(fixture.made == 2);
}

TEST_CASE("A backend of the build that could not be added is unavailable, and what the catalogue holds still opens", "[host][opener][partial]")
{
    const Fixture fixture;
    auto no_wait = options_for("fake");
    no_wait.lock_wait = std::chrono::milliseconds::zero();

    CHECK(fixture.partial_opener().open(options_for("tsduck")).error() == Error::backend_unavailable);
    CHECK(fixture.partial_opener().open(options_for("no such backend")).error() == Error::unknown_backend);
    CHECK(fixture.partial_opener().open(no_wait).error() == Error::invalid_option);
    CHECK(fixture.made == 0);
    CHECK(fixture.partial_opener().open(options_for("fake")).has_value());
    CHECK(fixture.made == 1);
}

TEST_CASE("Why a backend is absent is written as a warning to the sink of each session that is opened", "[host][opener][partial]")
{
    const Fixture fixture;
    const auto sink = std::make_shared<RecordingSink>();
    auto options = options_for("fake");
    options.log = sink;

    const auto first = fixture.partial_opener().open(options);
    const auto second = fixture.partial_opener().open(options);

    REQUIRE(first);
    REQUIRE(second);
    const std::scoped_lock lock(sink->mutex);
    std::size_t told = 0;
    for (const auto& [level, text] : sink->lines) {
        if (level == qvntuner::LogSink::Level::warning && text.contains("tsduck") && text.contains("Win32 error 126")) { ++told; }
    }
    CHECK(told >= 1);
}

TEST_CASE("A backend that throws as it is made is a backend that is unavailable, and nothing leaves the call", "[host][opener]")
{
    const Fixture fixture;
    const auto sink = std::make_shared<RecordingSink>();
    auto options = options_for("throws");
    options.log = sink;

    const auto opened = fixture.opener().open(options);

    REQUIRE_FALSE(opened);
    CHECK(opened.error() == Error::backend_unavailable);
    const std::scoped_lock lock(sink->mutex);
    bool told = false;
    for (const auto& [level, text] : sink->lines) { told = told || (level == qvntuner::LogSink::Level::error && text.contains("session open")); }
    CHECK(told);
}

TEST_CASE("A host opens a session with the plan, the quirks and the failure count it holds", "[host][opener][parts]")
{
    const Fixture fixture;
    auto parts = host_parts();
    auto plan = parts.plans->make(parts.plans->names().back());
    REQUIRE(plan);
    parts.carrier_plan = *plan;
    parts.quirks = std::make_shared<const application::DeviceQuirkTable>();
    parts.failures->record();

    const auto opened = fixture.opener().open(options_for("fake"), parts);

    REQUIRE(opened);
    const auto held = qvntuner::SessionAccess().hold(*opened);
    const auto& roles = *testing::present(held).roles;
    CHECK(&roles.carrier_plan == parts.carrier_plan.get());
    CHECK(dynamic_cast<const host::OwnedQuirkedProbe*>(roles.probe) != nullptr);
    CHECK(roles.log_failures() == 1);
}

TEST_CASE("A host with no quirks and no plan of its own gets the platform probe and the first plan of its table", "[host][opener][parts]")
{
    const Fixture fixture;
    const auto parts = host_parts();

    const auto opened = fixture.opener().open(options_for("fake"), parts);

    REQUIRE(opened);
    const auto held = qvntuner::SessionAccess().hold(*opened);
    const auto& roles = *testing::present(held).roles;
    const auto first = parts.plans->make(parts.plans->names().front());
    REQUIRE(first);
    CHECK(dynamic_cast<const host::OwnedQuirkedProbe*>(roles.probe) == nullptr);
    CHECK(dynamic_cast<const host::OwnedCachedProbe*>(roles.probe) != nullptr);
    CHECK(roles.log_failures() == 0);
    CHECK(roles.carrier_plan.groups().size() == (*first)->groups().size());
}

TEST_CASE("A host that brings no logger, no counter or no plan table is a violated precondition", "[host][opener][parts]")
{
    const qvn::testing::PreconditionTrap trap;
    const Fixture fixture;
    auto no_log = host_parts();
    no_log.log = nullptr;
    auto no_counter = host_parts();
    no_counter.failures = nullptr;
    auto no_plans = host_parts();
    no_plans.plans = nullptr;

    CHECK_THROWS_AS(testing::discard(fixture.opener().open(options_for("fake"), no_log)), qvn::testing::PreconditionViolation);
    CHECK_THROWS_AS(testing::discard(fixture.opener().open(options_for("fake"), no_counter)), qvn::testing::PreconditionViolation);
    CHECK_THROWS_AS(testing::discard(fixture.opener().open(options_for("fake"), no_plans)), qvn::testing::PreconditionViolation);
}
