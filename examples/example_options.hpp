#pragma once

#include <charconv>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "qvntuner/catalog.hpp"
#include "qvntuner/qvntuner.hpp"

/// @brief The exit codes of the examples: a failure at run time, a command line that cannot be used, a guide that could not be written.
enum ExitCode : int { exit_failure = 1, exit_usage = 2, exit_guide = 3 };

/// @brief Reads the options every example shares and the arguments that remain.
/// @details A command line that cannot be read is refused with a message, never by an exception: the numbers are read with
/// `std::from_chars`, which refuses text that is not a number and a number that does not fit.
class ExampleArguments final {
public:
    /// @brief Reads `--backend`, `--source` and `--data` from the command line.
    /// @param argc The number of arguments.
    /// @param argv The arguments.
    /// @return The arguments, or the message that says which option has no value.
    [[nodiscard]] static std::expected<ExampleArguments, std::string> read(int argc, char** argv)
    {
        ExampleArguments arguments;
        for (int at = 1; at < argc; ++at) {
            const std::string_view argument = argv[at];
            std::string* target = arguments.target_of(argument);
            if (target == nullptr) {
                arguments.rest.emplace_back(argument);
            } else if (at + 1 < argc) {
                *target = argv[++at];
            } else {
                return std::unexpected("The option " + std::string(argument) + " needs a value.");
            }
        }
        return arguments;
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
    ExampleArguments() = default;

    [[nodiscard]] std::string* target_of(std::string_view option) noexcept
    {
        if (option == "--backend") { return &options.backend; }
        if (option == "--source") { return &options.source; }
        if (option == "--data") { return &options.data_folder; }
        return nullptr;
    }
};
