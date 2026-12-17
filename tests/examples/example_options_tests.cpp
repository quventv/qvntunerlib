#include <chrono>
#include <cstddef>
#include <expected>
#include <initializer_list>
#include <string>
#include <string_view>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "example_options.hpp"

namespace {

/// @brief Holds the text of a command line and the pointers `main` would receive.
class CommandLine {
public:
    /// @brief Makes a command line of the program name and some words.
    /// @param words The words after the program name.
    CommandLine(std::initializer_list<std::string_view> words)
    {
        words_.emplace_back("qvntuner-example");
        for (const auto word : words) { words_.emplace_back(word); }
        for (auto& word : words_) { pointers_.push_back(word.data()); }
    }

    /// @brief Counts the words, the program name included.
    /// @return The count `main` would receive.
    [[nodiscard]] int count() const noexcept { return static_cast<int>(pointers_.size()); }
    /// @brief Gets the pointers to the words.
    /// @return The array `main` would receive.
    [[nodiscard]] char** values() noexcept { return pointers_.data(); }

private:
    /// @brief The text of the words.
    std::vector<std::string> words_;
    /// @brief The pointers to the words.
    std::vector<char*> pointers_;
};

/// @brief Reads a command line and gives what the example would read.
/// @param words The words after the program name.
/// @return The arguments, or the refusal.
std::expected<ExampleArguments, std::string> read(std::initializer_list<std::string_view> words)
{
    CommandLine line(words);
    return ExampleArguments::read(line.count(), line.values());
}

} // namespace

TEST_CASE("The three options and the arguments that remain are read in order", "[examples][options]")
{
    const auto arguments = read({"--backend", "satip", "scan", "--source", "192.0.2.1", "--data", "folder", "7"});

    REQUIRE(arguments);
    CHECK(arguments->options.backend == "satip");
    CHECK(arguments->options.source == "192.0.2.1");
    CHECK(arguments->options.data_folder == "folder");
    CHECK(arguments->rest == std::vector<std::string>{"scan", "7"});
    CHECK_FALSE(arguments->help);
}

TEST_CASE("A command line with no argument keeps the defaults of the library", "[examples][options]")
{
    const auto arguments = read({});

    REQUIRE(arguments);
    CHECK(arguments->rest.empty());
    CHECK(arguments->options.backend == qvntuner::Options{}.backend);
}

TEST_CASE("Help stops the reading before an error that follows it", "[examples][options]")
{
    for (const std::string_view help : {"--help", "-h"}) {
        INFO(help);
        const auto arguments = read({help, "--bogus", "--backend"});
        REQUIRE(arguments);
        CHECK(arguments->help);
    }
    CHECK_FALSE(read({"--bogus", "--help"}));
}

TEST_CASE("An option that is not known, in either form, is refused by name", "[examples][options]")
{
    for (const std::string_view option : {"--bogus", "-x", "-", "--"}) {
        INFO(option);
        const auto arguments = read({option});
        REQUIRE_FALSE(arguments);
        CHECK(arguments.error().contains(std::string(option)));
    }
}

TEST_CASE("An option given twice is refused even with the same value", "[examples][options]")
{
    for (const std::string_view option : {"--backend", "--source", "--data"}) {
        INFO(option);
        const auto arguments = read({option, "a", option, "a"});
        REQUIRE_FALSE(arguments);
        CHECK(arguments.error().contains("twice"));
        CHECK(arguments.error().contains(std::string(option)));
    }
}

TEST_CASE("An option with no value, or a value that is another option, is refused", "[examples][options]")
{
    for (const auto& arguments : {read({"--backend"}), read({"--source", "--data", "x"}), read({"scan", "--data"})}) {
        REQUIRE_FALSE(arguments);
        CHECK(arguments.error().contains("needs a value"));
    }
}

TEST_CASE("A number is a whole number that fits, and nothing else", "[examples][options]")
{
    const auto arguments = read({"42", "4294967295", "4294967296", "99999999999", "12a", "", " 1", "+1", "0x10"});
    REQUIRE(arguments);

    CHECK(arguments->number(0, "count") == 42);
    CHECK(arguments->number(1, "count") == 4294967295U);
    for (std::size_t position = 2; position < 9; ++position) {
        INFO(position);
        const auto refused = arguments->number(position, "count");
        REQUIRE_FALSE(refused);
        CHECK(refused.error().contains("count"));
    }
    const auto missing = arguments->number(9, "count");
    REQUIRE_FALSE(missing);
    CHECK(missing.error().contains("missing"));
}

TEST_CASE("The usage names the program and the defaults, and an unreadable line gives the usage status", "[examples][options]")
{
    const ExampleUsage usage{"qvntuner-demo", "Does one thing.", "<number>"};

    CHECK(usage.line() == "usage: qvntuner-demo [options] <number>");
    CHECK(ExampleUsage{"qvntuner-demo", "x", ""}.line() == "usage: qvntuner-demo [options]");
    CHECK(usage.text().contains(qvntuner::Options{}.backend));

    CommandLine bad({"--bogus"});
    bool ran = false;
    CHECK(run_example(bad.count(), bad.values(), usage, [&](const ExampleArguments&) { ran = true; return 0; }) == exit_usage);
    CHECK_FALSE(ran);
    CommandLine good({"--backend", "a"});
    CHECK(run_example(good.count(), good.values(), usage, [&](const ExampleArguments& given) { ran = given.options.backend == "a"; return 5; }) == 5);
    CHECK(ran);
}

TEST_CASE("The exit status of a scan is zero only for a completed one", "[examples][status]")
{
    CHECK(exit_status_of(qvntuner::ScanOutcome::completed) == 0);
    CHECK(exit_status_of(qvntuner::ScanOutcome::interrupted) == exit_failure);
    CHECK(exit_status_of(qvntuner::ScanOutcome::nothing_found) == exit_failure);
    CHECK(exit_status_of(qvntuner::ScanOutcome::none) == exit_failure);
}

TEST_CASE("A time of the guide is written in the zone of the machine, and a format with nothing gives nothing", "[examples][time]")
{
    // Noon UTC is the same date in every zone.
    const std::chrono::sys_seconds noon = std::chrono::sys_days(std::chrono::year(2026) / 6 / 15) + std::chrono::hours(12);

    CHECK(local_text(noon, "%Y-%m") == "2026-06");
    CHECK(local_text(noon, "").empty());
    CHECK(local_text(noon, "%H:%M").size() == 5);
}
