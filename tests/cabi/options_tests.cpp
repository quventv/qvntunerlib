#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <utility>

#include <catch2/catch_test_macros.hpp>

#include "cabi/first_version.hpp"
#include "cabi/log_relay.hpp"
#include "cabi/options_reader.hpp"
#include "cabi/publication.hpp"
#include "fixtures.hpp"

using qvn::cabi::LogRelay;
using qvn::cabi::OptionsReader;
using qvn::cabi::Publication;
using qvn::cabi::testing::LineKeeper;

TEST_CASE("The options start with their defaults and the size the caller compiled", "[cabi][options]")
{
    qvn_options options;
    std::memset(&options, 0xAB, sizeof options);

    REQUIRE(qvn_options_init(&options) == QVN_STATUS_OK);

    CHECK(options.struct_size == sizeof(qvn_options));
    CHECK(options.lock_wait_ms == 8000);
    CHECK(options.backend == nullptr);
    CHECK(options.source == nullptr);
    CHECK(options.data_folder == nullptr);
    CHECK(options.plan == nullptr);
    CHECK(options.plan_table == nullptr);
    CHECK(options.log_function == nullptr);
    CHECK(options.log_user == nullptr);
    CHECK(qvn_options_init(nullptr) == QVN_STATUS_INVALID_ARGUMENT);
}

TEST_CASE("Null texts take the defaults of the C++ interface and given texts are copied", "[cabi][options]")
{
    qvn_options options;
    REQUIRE(qvn_options_init(&options) == QVN_STATUS_OK);
    const qvntuner::Options defaults;

    const auto bare = OptionsReader().read(options);
    REQUIRE(bare);
    CHECK(bare->options.backend == defaults.backend);
    CHECK(bare->options.source == defaults.source);
    CHECK(bare->options.data_folder.empty());
    CHECK(bare->options.plan.empty());
    CHECK(bare->options.plan_table.empty());
    CHECK(bare->options.lock_wait == defaults.lock_wait);
    CHECK(bare->options.log == nullptr);
    CHECK(bare->log == nullptr);

    std::string source = "/dev/dvb/adapter1";
    options.backend = "recording";
    options.source = source.c_str();
    options.data_folder = "folder";
    options.plan = "one";
    options.plan_table = "table";
    options.lock_wait_ms = 2500;
    const auto filled = OptionsReader().read(options);
    source = "changed";
    REQUIRE(filled);
    CHECK(filled->options.backend == "recording");
    CHECK(filled->options.source == "/dev/dvb/adapter1");
    CHECK(filled->options.data_folder == "folder");
    CHECK(filled->options.plan == "one");
    CHECK(filled->options.plan_table == "table");
    CHECK(filled->options.lock_wait == std::chrono::milliseconds(2500));
}

TEST_CASE("A structure smaller than the first version is refused", "[cabi][options]")
{
    qvn_options options;
    REQUIRE(qvn_options_init(&options) == QVN_STATUS_OK);

    for (const std::uint32_t size : {0U, 4U, static_cast<std::uint32_t>(sizeof(qvn_options)) - 1U}) {
        options.struct_size = size;
        const auto read = OptionsReader().read(options);
        REQUIRE_FALSE(read);
        CHECK(read.error() == QVN_STATUS_INVALID_ARGUMENT);
    }
}

TEST_CASE("A function of the caller makes a relay that carries the lines and the pointer it was given", "[cabi][options][log]")
{
    LineKeeper keeper;
    qvn_options options;
    REQUIRE(qvn_options_init(&options) == QVN_STATUS_OK);
    options.log_function = &LineKeeper::keep;
    options.log_user = &keeper;

    const auto read = OptionsReader().read(options);

    REQUIRE(read);
    REQUIRE(read->log != nullptr);
    CHECK(read->options.log == read->log);
    read->log->write(qvntuner::LogSink::Level::warning, "a line");
    REQUIRE(keeper.lines.size() == 1);
    CHECK(keeper.lines[0].level == QVN_LOG_WARNING);
    CHECK(keeper.lines[0].text == "a line");
    CHECK(keeper.lines[0].length == 6);
}

TEST_CASE("The relay gives every level its constant and cuts a long line without allocating", "[cabi][log]")
{
    LineKeeper keeper;
    LogRelay relay(&LineKeeper::keep, &keeper);
    using Level = qvntuner::LogSink::Level;
    const std::array<std::pair<Level, std::uint32_t>, 5> levels{{{Level::trace, QVN_LOG_TRACE}, {Level::debug, QVN_LOG_DEBUG}, {Level::info, QVN_LOG_INFO},
        {Level::warning, QVN_LOG_WARNING}, {Level::error, QVN_LOG_ERROR}}};
    for (const auto& [level, constant] : levels) { relay.write(level, "x"); }
    relay.write(Level::info, std::string(2000, 'y'));
    relay.write(Level::info, std::string(LogRelay::longest_line, 'z'));

    REQUIRE(keeper.lines.size() == 7);
    for (std::size_t index = 0; index < levels.size(); ++index) { CHECK(keeper.lines[index].level == levels[index].second); }
    CHECK(keeper.lines[5].length == LogRelay::longest_line);
    CHECK(keeper.lines[5].text == std::string(LogRelay::longest_line, 'y'));
    CHECK(keeper.lines[6].text == std::string(LogRelay::longest_line, 'z'));
}

TEST_CASE("A record is published whole, and a structure of the caller that is smaller is refused", "[cabi][publication]")
{
    /// @brief A structure of the caller with room after the record.
    struct Roomy {
        /// @brief The record.
        qvn_scan_band band;
        /// @brief The bytes after it.
        std::uint64_t beyond;
    };
    Roomy roomy{};
    roomy.band.struct_size = sizeof(Roomy);
    roomy.beyond = 0x1122334455667788ULL;
    qvn_scan_band record{};
    record.struct_size = sizeof(qvn_scan_band);
    record.has_services = 1;
    record.frequency_hz = 546'000'000;
    record.services = 11;

    CHECK(Publication().into(&roomy.band, record) == QVN_STATUS_OK);
    CHECK(roomy.band.struct_size == sizeof(Roomy));
    CHECK(roomy.band.frequency_hz == 546'000'000);
    CHECK(roomy.band.services == 11);
    CHECK(roomy.beyond == 0x1122334455667788ULL);

    qvn_scan_band small{};
    small.struct_size = sizeof(qvn_scan_band) - 1;
    CHECK(Publication().into(&small, record) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(small.frequency_hz == 0);
}

TEST_CASE("A structure of exactly the first version is read, and one larger than this library knows is read as far as it knows", "[cabi][options][compatibility]")
{
    /// @brief A structure of the caller with room after the options.
    struct Roomy {
        /// @brief The options.
        qvn_options options;
        /// @brief The bytes after them.
        std::uint64_t beyond;
    };
    Roomy roomy{};
    REQUIRE(qvn_options_init(&roomy.options) == QVN_STATUS_OK);
    roomy.options.backend = "recording";
    roomy.options.lock_wait_ms = 2000;

    roomy.options.struct_size = qvn::cabi::FirstVersion<qvn_options>::size;
    roomy.beyond = 0xFFFFFFFFFFFFFFFFULL;
    const auto exact = OptionsReader().read(roomy.options);
    roomy.options.struct_size = sizeof(Roomy);
    const auto larger = OptionsReader().read(roomy.options);

    REQUIRE(exact);
    CHECK(exact->options.backend == "recording");
    CHECK(exact->options.lock_wait == std::chrono::milliseconds(2000));
    REQUIRE(larger);
    CHECK(larger->options.backend == "recording");
    CHECK(larger->options.lock_wait == std::chrono::milliseconds(2000));
    CHECK(larger->log == nullptr);
}

TEST_CASE("The first version has the sizes the header was released with", "[cabi][options][compatibility]")
{
    using qvn::cabi::FirstVersion;
    CHECK(FirstVersion<qvn_options>::size == 64);
    CHECK(FirstVersion<qvn_component>::size == 40);
    CHECK(FirstVersion<qvn_channel>::size == 72);
    CHECK(FirstVersion<qvn_scan_status>::size == 64);
    CHECK(FirstVersion<qvn_scan_band>::size == 24);
    CHECK(FirstVersion<qvn_channel_guide>::size == 24);
    CHECK(FirstVersion<qvn_guide_event>::size == 56);
    CHECK(FirstVersion<qvn_guide_rating>::size == 16);
    CHECK(FirstVersion<qvn_clock_comparison>::size == 32);
    CHECK(FirstVersion<qvn_guide_refresh_status>::size == 56);
    CHECK(FirstVersion<qvn_signal_reading>::size == 64);
}