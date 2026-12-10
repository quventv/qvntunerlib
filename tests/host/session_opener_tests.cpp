#include <atomic>
#include <chrono>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "fake_backend.hpp"
#include "host/session_opener.hpp"
#include "scratch_path.hpp"

using namespace qvn;
using qvntuner::Error;

namespace {

/// @brief Keeps the lines the library writes.
class RecordingSink final : public qvntuner::LogSink {
public:
    void write(Level level, std::string_view message) noexcept override
    {
        const std::scoped_lock lock(mutex);
        lines.emplace_back(level, std::string(message));
    }

    std::mutex mutex;
    std::vector<std::pair<Level, std::string>> lines;
};

/// @brief A catalogue of three backends: one that opens, one with no tuner and one that is never made.
struct Fixture {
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
    }

    [[nodiscard]] host::SessionOpener opener() const { return host::SessionOpener(catalogue); }

    std::shared_ptr<testing::FakeBackendState> state = std::make_shared<testing::FakeBackendState>();
    session::BackendCatalogue catalogue;
    std::atomic<int> made{0};
    std::string source;
    std::chrono::milliseconds wait{};
};

qvntuner::Options options_for(std::string backend)
{
    qvntuner::Options options;
    options.backend = std::move(backend);
    return options;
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

TEST_CASE("The data folder is made when the options name one, and each open makes a session of its own", "[host][opener]")
{
    Fixture fixture;
    const testing::ScratchPath folder("qvn-session-opener");
    auto options = options_for("fake");
    options.data_folder = folder.path().string();

    const auto first = fixture.opener().open(options);
    const auto second = fixture.opener().open(options);

    CHECK(first.has_value());
    CHECK(second.has_value());
    CHECK(std::filesystem::is_directory(folder.path()));
    CHECK(fixture.made == 2);
    std::error_code ignored;
    std::filesystem::remove_all(folder.path(), ignored);
}