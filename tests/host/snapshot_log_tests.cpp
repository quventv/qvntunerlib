#include <cstddef>
#include <memory>
#include <mutex>
#include <sstream>
#include <stdexcept>
#include <string>

#include <catch2/catch_test_macros.hpp>
#include <spdlog/logger.h>
#include <spdlog/pattern_formatter.h>
#include <spdlog/sinks/base_sink.h>
#include <spdlog/sinks/ostream_sink.h>

#include "host/snapshot_log.hpp"

using qvn::host::SnapshotLog;

namespace {

/// @brief Holds a logger that writes to a text, one line to a message, at the lowest level.
struct Written {
    /// @brief Makes the logger.
    Written() : logger(std::make_shared<spdlog::logger>("snapshot", std::make_shared<spdlog::sinks::ostream_sink_mt>(text)))
    {
        logger->set_level(spdlog::level::trace);
        logger->set_formatter(std::make_unique<spdlog::pattern_formatter>("[%l] %v", spdlog::pattern_time_type::local, "\n"));
    }

    /// @brief Counts the lines that hold a text.
    /// @param part The text.
    /// @return The number of lines.
    [[nodiscard]] std::size_t lines_with(const std::string& part) const
    {
        std::size_t count = 0;
        const auto all = text.str();
        for (auto at = all.find(part); at != std::string::npos; at = all.find(part, at + 1)) { ++count; }
        return count;
    }

    /// @brief What the logger wrote.
    std::ostringstream text;
    /// @brief The logger.
    std::shared_ptr<spdlog::logger> logger;
};

/// @brief Refuses every line it is given.
class RefusingSink final : public spdlog::sinks::base_sink<std::mutex> {
protected:
    /// @inheritdoc
    void sink_it_(const spdlog::details::log_msg&) override { throw std::runtime_error("sink"); }
    /// @inheritdoc
    void flush_() override {}
};

} // namespace

TEST_CASE("A log needs a logger", "[host][snapshot][log]")
{
    CHECK_THROWS_AS(SnapshotLog(nullptr, "Guide"), std::invalid_argument);
}

TEST_CASE("A reason is warned about once, under the subject of the log", "[host][snapshot][log]")
{
    const Written written{};
    SnapshotLog log(written.logger, "Guide");

    log.warn_once("could not be written");
    log.warn_once("could not be written");
    log.warn_once("is malformed or unsupported; kept aside");

    CHECK(written.lines_with("[warning] Guide snapshot could not be written.") == 1);
    CHECK(written.lines_with("[warning] Guide snapshot is malformed or unsupported; kept aside.") == 1);
    CHECK(log.lost() == 0);
}

TEST_CASE("Two logs of different subjects warn about the same reason each", "[host][snapshot][log]")
{
    const Written written{};
    SnapshotLog guide(written.logger, "Guide");
    SnapshotLog lineup(written.logger, "Lineup");

    guide.warn_once("could not be read; kept in place");
    lineup.warn_once("could not be read; kept in place");

    CHECK(written.lines_with("Guide snapshot could not be read") == 1);
    CHECK(written.lines_with("Lineup snapshot could not be read") == 1);
}

TEST_CASE("The reasons that are warned about are bounded, and the ones past the bound are counted", "[host][snapshot][log]")
{
    const Written written{};
    SnapshotLog log(written.logger, "Guide");
    for (std::size_t each = 0; each < SnapshotLog::most_reasons; ++each) { log.warn_once("reason " + std::to_string(each)); }
    REQUIRE(log.lost() == 0);

    log.warn_once("one more");
    log.warn_once("reason 0");

    CHECK(written.lines_with("[warning]") == SnapshotLog::most_reasons);
    CHECK(written.lines_with("one more") == 0);
    CHECK(log.lost() == 1);
}

TEST_CASE("A cause and a plain line are written at debug and information level", "[host][snapshot][log]")
{
    const Written written{};
    SnapshotLog log(written.logger, "Lineup");

    log.note_cause("malformed JSON");
    log.debug("no snapshot was found");
    log.info("3 channels were read");

    CHECK(written.lines_with("[debug] Lineup snapshot cause: malformed JSON.") == 1);
    CHECK(written.lines_with("[debug] Lineup snapshot: no snapshot was found.") == 1);
    CHECK(written.lines_with("[info] Lineup snapshot: 3 channels were read.") == 1);
}

TEST_CASE("The exception being handled is written, and one that names a folder is withheld", "[host][snapshot][log]")
{
    const Written written{};
    SnapshotLog log(written.logger, "Guide");

    try { throw std::runtime_error("number outside range"); } catch (...) { log.note_handled(); }
    try { throw std::runtime_error("C:/Users/someone/guide.json"); } catch (...) { log.note_handled(); }

    CHECK(written.lines_with("cause: number outside range.") == 1);
    CHECK(written.lines_with("cause: withheld.") == 1);
    CHECK(written.lines_with("someone") == 0);
}

TEST_CASE("A logger that fails is counted and never throws", "[host][snapshot][log]")
{
    auto logger = std::make_shared<spdlog::logger>("refusing", std::make_shared<RefusingSink>());
    logger->set_level(spdlog::level::trace);
    logger->set_error_handler([](const std::string&) { throw std::runtime_error("handler"); });
    SnapshotLog log(logger, "Guide");

    CHECK_NOTHROW(log.warn_once("could not be written"));
    CHECK_NOTHROW(log.note_cause("cause"));
    CHECK_NOTHROW(log.debug("text"));
    CHECK_NOTHROW(log.info("text"));

    CHECK(log.lost() == 4);
}
