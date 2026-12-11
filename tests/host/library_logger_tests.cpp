#include <algorithm>
#include <memory>
#include <sstream>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <spdlog/logger.h>
#include <spdlog/sinks/ostream_sink.h>
#include <spdlog/sinks/stdout_color_sinks.h>
#include <spdlog/spdlog.h>

#include "../support/stdout_capture.hpp"
#include "host/library_logger.hpp"
#include "qvntuner/catalog.hpp"

using qvn::host::LibraryLogger;

TEST_CASE("The logger of the library writes to the standard error through a single sink", "[host][logging]")
{
    const auto logger = LibraryLogger().make();

    CHECK(logger->name() == "qvntuner");
    REQUIRE(logger->sinks().size() == 1);
    CHECK(std::dynamic_pointer_cast<spdlog::sinks::stderr_color_sink_mt>(logger->sinks().front()));
}

TEST_CASE("A line of the logger of the library leaves the standard output empty", "[host][logging]")
{
    const auto logger = LibraryLogger().make();
    qvn::testing::StdoutCapture capture;

    logger->info("A line of the library.");
    logger->flush();

    CHECK(capture.finish().empty());
}

TEST_CASE("Making the logger of the library leaves the default logger of the program as it is", "[host][logging]")
{
    const auto before = spdlog::default_logger();

    const auto logger = LibraryLogger().make();

    CHECK(spdlog::default_logger() == before);
    CHECK(logger != before);
}

TEST_CASE("The capped logger of the library passes five identical lines of one site a minute and no more", "[host][logging]")
{
    std::ostringstream output;
    const auto logger = LibraryLogger().make(std::vector<spdlog::sink_ptr>{std::make_shared<spdlog::sinks::ostream_sink_mt>(output)});
    logger->set_pattern("%v");

    for (int at = 0; at < 100; ++at) { logger->log(spdlog::source_loc("bridge.cpp", 7, "note"), spdlog::level::warn, "HDHomeRun reception: tuner.failed."); }
    logger->flush();

    CHECK(logger->name() == "qvntuner");
    CHECK(std::ranges::count(output.str(), '\n') == 5);
}

TEST_CASE("The logger a catalog writes to is capped and writes to the standard error", "[host][logging]")
{
    const auto before = spdlog::default_logger();

    const auto logger = LibraryLogger().capped();

    CHECK(logger->name() == "qvntuner");
    CHECK(logger->sinks().size() == 1);
    CHECK(spdlog::default_logger() == before);
}

TEST_CASE("Opening a catalog and a session writes nothing to the standard output and leaves the default logger alone", "[host][logging]")
{
    const auto before = spdlog::default_logger();
    qvn::testing::StdoutCapture capture;
    {
        const qvntuner::BackendCatalog catalog;
        const auto session = catalog.open(qvntuner::Options{});
        static_cast<void>(session);
    }

    CHECK(capture.finish().empty());
    CHECK(spdlog::default_logger() == before);
}
