#pragma once

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <ctime>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <format>
#include <iostream>
#include <optional>
#include <string>
#include <span>
#include <string_view>
#include <system_error>
#include <thread>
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
    /// @brief Reads `--backend`, `--source` and `--data` from the command line, and stops at `--help` or `-h`.
    /// @param argc The number of arguments.
    /// @param argv The arguments.
    /// @return The arguments, or the message that says which option has no value, is given twice or is not one of the three.
    [[nodiscard]] static std::expected<ExampleArguments, std::string> read(int argc, char** argv)
    {
        ExampleArguments arguments;
        for (int at = 1; at < argc; ++at) {
            const std::string_view argument = argv[at];
            if (argument == "--help" || argument == "-h") {
                arguments.help = true;
                return arguments;
            }
            std::string* target = arguments.target_of(argument);
            if (target == nullptr) {
                if (argument.starts_with('-')) { return std::unexpected("The option " + std::string(argument) + " is not known."); }
                arguments.rest.emplace_back(argument);
            } else if (std::ranges::find(arguments.given, argument) != arguments.given.end()) {
                return std::unexpected("The option " + std::string(argument) + " is given twice.");
            } else if (at + 1 < argc && !std::string_view(argv[at + 1]).starts_with("--")) {
                arguments.given.emplace_back(argument);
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
    /// @brief Whether the command line asked for help; the other members are then not complete.
    bool help = false;

private:
    /// @brief The options already read, so that one given twice is refused.
    std::vector<std::string> given;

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
    const auto arguments = ExampleArguments::read(argc, argv);
    if (!arguments) {
        std::cerr << arguments.error() << '\n' << usage.line() << '\n';
        return exit_usage;
    }
    if (arguments->help) {
        std::cout << usage.text();
        return 0;
    }
    return std::forward<Body>(body)(*arguments);
}

/// @brief Gives the exit status of a scan.
/// @param outcome How the scan ended.
/// @return 0 for a completed scan; otherwise `exit_failure`, with the reason on the standard error.
[[nodiscard]] inline int exit_status_of(qvntuner::ScanOutcome outcome)
{
    switch (outcome) {
    case qvntuner::ScanOutcome::completed: return 0;
    case qvntuner::ScanOutcome::interrupted:
        std::cerr << "The scan was interrupted, or the tuner was taken; the line-up was kept.\n";
        return exit_failure;
    case qvntuner::ScanOutcome::nothing_found:
        std::cerr << "The scan found no service; check that a tuner is available and that the plan fits where you are.\n";
        return exit_failure;
    case qvntuner::ScanOutcome::none:
        std::cerr << "The scan ended with no outcome.\n";
        return exit_failure;
    }
    std::unreachable();
}

/// @brief Waits for a scan that has been started to end, writing its progress on one line.
/// @param session The session that runs the scan.
/// @return The status the scan ended with, or the message that says it never began.
[[nodiscard]] inline std::expected<qvntuner::ScanStatus, std::string> wait_for_scan(const qvntuner::Session& session)
{
    constexpr auto poll = std::chrono::milliseconds(500);
    constexpr auto start_wait = std::chrono::seconds(10);
    const auto begun = std::chrono::steady_clock::now();
    bool seen_running = false;
    for (;;) {
        const auto status = session.scan_status();
        seen_running = seen_running || status.running;
        if (!status.running && (seen_running || status.outcome != qvntuner::ScanOutcome::none)) {
            std::cout << '\n';
            return status;
        }
        if (!seen_running && std::chrono::steady_clock::now() - begun > start_wait) {
            return std::unexpected("The scan did not begin within " + std::to_string(start_wait.count()) + " seconds.");
        }
        std::cout << "Asked " << status.asked << " of " << status.total << " carriers, " << status.services << " services\r" << std::flush;
        std::this_thread::sleep_for(poll);
    }
}

/// @brief Writes the line-up, one channel to a line.
/// @param session The session that holds it.
inline void print_channels(const qvntuner::Session& session)
{
    for (const auto& channel : session.channels()) { std::cout << channel.number << '\t' << channel.name << '\t' << channel.frequency_hz << " Hz\n"; }
}

/// @brief Waits for the scan that has been started, writes the line-up it left and gives the exit status.
/// @param session The session that runs the scan.
/// @return 0 for a completed scan, otherwise `exit_failure` with the reason on the standard error.
[[nodiscard]] inline int finish_scan(const qvntuner::Session& session)
{
    const auto status = wait_for_scan(session);
    if (!status) {
        std::cerr << status.error() << '\n';
        return exit_failure;
    }
    print_channels(session);
    return exit_status_of(status->outcome);
}

/// @brief Writes a time of the guide as the clock of this machine shows it.
/// @param time The time, in UTC.
/// @param format A `std::strftime` format, such as `%H:%M`.
/// @return The text, in the time zone of the machine; empty when the machine cannot convert the time.
/// @remarks The standard time zone database is not available on every platform the library builds for, so the C library converts.
[[nodiscard]] inline std::string local_text(std::chrono::sys_seconds time, const char* format)
{
    const std::time_t seconds = std::chrono::system_clock::to_time_t(time);
    std::tm broken{};
#ifdef _WIN32
    if (localtime_s(&broken, &seconds) != 0) { return {}; }
#else
    if (localtime_r(&seconds, &broken) == nullptr) { return {}; }
#endif
    std::array<char, 64> text{};
    const std::size_t length = std::strftime(text.data(), text.size(), format, &broken);
    return std::string(text.data(), length);
}

/// @brief Reads a channel for a number of seconds and hands each read to a function.
/// @tparam Sink Takes the bytes of one read and answers whether the reading goes on.
/// @param stream The open channel.
/// @param seconds How long to read; the last read waits no longer than what is left.
/// @param sink Receives each read, which holds whole packets of the transport stream.
/// @return The end that stopped the reading before the time was up; nothing when the time ran out or the function stopped it.
template <std::predicate<std::span<const std::uint8_t>> Sink>
[[nodiscard]] std::optional<qvntuner::StreamEnd> read_for(qvntuner::ChannelStream& stream, std::uint32_t seconds, Sink&& sink)
{
    constexpr std::size_t transport_packet_size = 188;
    // One buffer serves every read; a steady read allocates nothing.
    std::array<std::uint8_t, transport_packet_size * 64> buffer{};
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(seconds);
    for (auto now = std::chrono::steady_clock::now(); now < until; now = std::chrono::steady_clock::now()) {
        const auto wait = std::min<std::chrono::milliseconds>(std::chrono::seconds(1), std::chrono::ceil<std::chrono::milliseconds>(until - now));
        const auto count = stream.read(buffer, wait);
        if (count) {
            if (!sink(std::span<const std::uint8_t>(buffer.data(), *count))) { return std::nullopt; }
        } else if (count.error() != qvntuner::StreamEnd::idle) {
            return count.error();
        }
    }
    return std::nullopt;
}
