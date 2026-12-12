#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <string>

#include "example_options.hpp"

namespace {

/// @brief What `--help` shows for this example.
constexpr ExampleUsage usage{"find_channel",
    "Finds a channel by the identity of its service, <onid>.<tsid>.<sid>, which a scan does not change, and opens it for a few seconds.", "<identity> [<seconds>]"};

/// @brief Finds the channel and counts what it carries.
/// @param arguments The command line.
/// @return The exit status.
int find(const ExampleArguments& arguments)
{
    if (arguments.rest.empty()) {
        std::cerr << "The identity is missing.\n" << usage.line() << '\n';
        return exit_usage;
    }
    const auto identity = qvntuner::parse_channel_identity(arguments.rest.front());
    if (!identity) {
        std::cerr << "The identity '" << arguments.rest.front() << "' is refused: " << qvntuner::code_of(identity.error()) << '\n';
        return exit_usage;
    }
    const auto seconds = arguments.rest.size() > 1 ? arguments.number(1, "number of seconds") : std::expected<std::uint32_t, std::string>(2);
    if (!seconds) {
        std::cerr << seconds.error() << '\n' << usage.line() << '\n';
        return exit_usage;
    }
    auto session = arguments.open();
    if (!session) {
        std::cerr << session.error() << '\n';
        return exit_failure;
    }
    const auto channel = session->find_channel(*identity);
    if (!channel) {
        std::cerr << "No channel carries " << qvntuner::to_string(*identity) << ": " << qvntuner::code_of(channel.error()) << '\n';
        return exit_failure;
    }
    std::cout << channel->number << ' ' << channel->name << " (" << qvntuner::to_string(*identity) << ")\n";
    auto stream = session->open_channel(*identity);
    if (!stream) {
        std::cerr << "The channel did not open: " << qvntuner::code_of(stream.error()) << '\n';
        return exit_failure;
    }
    std::size_t bytes = 0;
    const auto ended = read_for(*stream, *seconds, [&bytes](std::span<const std::uint8_t> read) {
        bytes += read.size();
        return true;
    });
    if (ended) {
        std::cerr << "The channel ended before the time was up.\n";
        return exit_failure;
    }
    std::cout << bytes << " bytes read\n";
    return 0;
}

} // namespace

int main(int argc, char** argv)
{
    return run_example(argc, argv, usage, find);
}