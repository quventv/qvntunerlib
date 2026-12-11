#pragma once

#include <algorithm>
#include <charconv>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <format>
#include <iostream>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "qvntuner/catalog.hpp"
#include "qvntuner/qvntuner.hpp"

/// @brief The exit codes of the examples: a failure at run time, a command line that cannot be used, a guide that could not be written.
enum ExitCode : int { exit_failure = 1, exit_usage = 2, exit_guide = 3 };

/// @brief Describes an example to the person who asks it for help.
struct ExampleUsage {
    /// @brief The name of the program.
    std::string_view name;
    /// @brief What the program does, in one sentence.
    std::string_view purpose;
    /// @brief The arguments that are not options, as the usage line shows them; empty when there are none.
    std::string_view arguments;

    /// @brief Writes the usage line.
    /// @return The line, without a line end.
    [[nodiscard]] std::string line() const
    {
        return std::format("usage: {} [options]{}{}", name, arguments.empty() ? "" : " ", arguments);
    }

    /// @brief Writes the text `--help` shows.
    /// @return The text.
    [[nodiscard]] std::string text() const
    {
        const qvntuner::Options defaults;
        return std::format(
            "{}\n\n{}\n\noptions:\n"
            "  --backend <name>   the way of receiving; '{}' when none is named\n"
            "  --source <device>  the tuner, the recording or the address to receive from; '{}' when none is named\n"
            "  --data <folder>    the folder that keeps the line-up between runs\n"
            "  -h, --help         write this text and end with status 0\n",
            purpose, line(), defaults.backend, defaults.source);
    }
};

/// @brief Reads the options every example shares and the arguments that remain.
/// @details A command line that cannot be read is refused with a message, never by an exception: the numbers are read with
/// `std::from_chars`, which refuses text that is not a number and a number that does not fit.
class ExampleArguments final {
public:
    /// @brief Reads `--backend`, `--source` and `--data` from the command line.
    /// @param argc The number of arguments.
    /// @param argv The arguments.
    /// @return The arguments, or the message that says which option has no value or is not one of the three.
    [[nodiscard]] static std::expected<ExampleArguments, std::string> read(int argc, char** argv)
    {
        ExampleArguments arguments;
        for (int at = 1; at < argc; ++at) {
            const std::string_view argument = argv[at];
            std::string* target = arguments.target_of(argument);
            if (target == nullptr) {
                if (argument.starts_with("--")) { return std::unexpected("The option " + std::string(argument) + " is not known."); }
                arguments.rest.emplace_back(argument);
            } else if (at + 1 < argc) {
                *target = argv[++at];
            } else {
                return std::unexpected("The option " + std::string(argument) + " needs a value.");
            }
        }
        return arguments;
    }

    /// @brief Tells whether the command line asks for help.
    /// @param argc The number of arguments.
    /// @param argv The arguments.
    /// @return Whether `--help` or `-h` is among them.
    [[nodiscard]] static bool help_asked(int argc, char** argv)
    {
        if (argc < 2) { return false; }
        return std::any_of(argv + 1, argv + argc, [](const char* argument) { return argument == std::string_view("--help") || argument == std::string_view("-h"); });
    }

    /// @brief Opens the session the options describe.
    /// @return The session, or the message that says why it did not open.
    [[nodiscard]] std::expected<qvntuner::Session, std::string> open() const
    {
        auto session = qvntuner::BackendCatalog().open(options);
        if (!session) { return std::unexpected("The session did not open: " + std::string(qvntuner::code_of(session.error()))); }
        return std::move(*session);
    }

    /// @brief Reads one of the remaining arguments as a whole number.
    /// @param position The position among the remaining arguments.
    /// @param name What the argument is, for the message.
    /// @return The number, or the message that says what is wrong with the argument.
    [[nodiscard]] std::expected<std::uint32_t, std::string> number(std::size_t position, std::string_view name) const
    {
        if (position >= rest.size()) { return std::unexpected("The " + std::string(name) + " is missing."); }
        const std::string& text = rest[position];
        std::uint32_t value = 0;
        const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
        if (error != std::errc{} || end != text.data() + text.size()) {
            return std::unexpected("The " + std::string(name) + " must be a whole number from 0 to 4294967295, not '" + text + "'.");
        }
        return value;
    }

    /// @brief What the session is opened with.
    qvntuner::Options options;
    /// @brief The arguments that are not options, in order.
    std::vector<std::string> rest;

private:
    /// @brief Makes empty arguments for `read`.
    ExampleArguments() = default;

    /// @brief Finds the member an option sets.
    /// @param option The argument.
    /// @return The member, or null when the argument is not an option.
    [[nodiscard]] std::string* target_of(std::string_view option) noexcept
    {
        if (option == "--backend") { return &options.backend; }
        if (option == "--source") { return &options.source; }
        if (option == "--data") { return &options.data_folder; }
        return nullptr;
    }
};

/// @brief Answers `--help`, refuses an unreadable command line, otherwise runs the body.
/// @tparam Body Takes the arguments and returns the exit status.
/// @param argc The number of arguments.
/// @param argv The arguments.
/// @param usage What `--help` shows.
/// @param body The example.
/// @return 0 for `--help`, `exit_usage` for an unreadable command line, otherwise the status of the body.
template<std::invocable<const ExampleArguments&> Body>
[[nodiscard]] int run_example(int argc, char** argv, const ExampleUsage& usage, Body&& body)
{
    if (ExampleArguments::help_asked(argc, argv)) {
        std::cout << usage.text();
        return 0;
    }
    const auto arguments = ExampleArguments::read(argc, argv);
    if (!arguments) {
        std::cerr << arguments.error() << '\n' << usage.line() << '\n';
        return exit_usage;
    }
    return std::forward<Body>(body)(*arguments);
}
