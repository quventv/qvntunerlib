#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <string>

#include "example_options.hpp"

namespace {

/// @brief What `--help` shows for this example.
constexpr ExampleUsage usage{"stream_to_file", "Records a channel to a file for a number of seconds. A file that exists is overwritten.", "<channel> <file> <seconds>"};

/// @brief Records a channel to a file.
/// @param arguments The command line.
/// @return The exit status.
int record(const ExampleArguments& arguments)
{
    const auto channel = arguments.number(0, "channel");
    const auto seconds = arguments.number(2, "number of seconds");
    if (!channel || !seconds || arguments.rest.size() != 3) {
        std::cerr << (!channel ? channel.error() : !seconds ? seconds.error() : std::string("Three arguments are needed.")) << '\n'
                  << usage.line() << '\n';
        return exit_usage;
    }
    auto session = arguments.open();
    if (!session) {
        std::cerr << session.error() << '\n';
        return exit_failure;
    }
    auto stream = session->open_channel(*channel);
    if (!stream) {
        std::cerr << "The channel did not open: " << qvntuner::code_of(stream.error()) << '\n';
        return exit_failure;
    }
    std::ofstream file(arguments.rest[1], std::ios::binary);
    if (!file) {
        std::cerr << "The file " << arguments.rest[1] << " could not be opened for writing.\n";
        return exit_failure;
    }
    std::size_t written = 0;
    bool write_failed = false;
    const auto ended = read_for(*stream, *seconds, [&](std::span<const std::uint8_t> bytes) {
        file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        write_failed = !file;
        written += bytes.size();
        return !write_failed;
    });
    if (write_failed) {
        std::cerr << "The file could not be written after " << written << " bytes.\n";
        return exit_failure;
    }
    int status = 0;
    if (ended) {
        std::cerr << (*ended == qvntuner::StreamEnd::too_slow ? "The channel was cut off: the file did not keep up with it.\n" : "The channel ended.\n");
        status = exit_failure;
    }
    file.close();
    if (!file) {
        std::cerr << "The file could not be closed.\n";
        return exit_failure;
    }
    std::cout << written << " bytes written\n";
    return status;
}

} // namespace

int main(int argc, char** argv)
{
    return run_example(argc, argv, usage, record);
}
