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

/// @brief The size of a packet of a transport stream in bytes, which every read of a channel gives a whole number of.
constexpr std::size_t transport_packet_size = 188;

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
    // One buffer serves every read; a steady read allocates nothing.
    std::array<std::uint8_t, transport_packet_size * 64> buffer{};
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(*seconds);
    std::size_t written = 0;
    int status = 0;
    for (auto now = std::chrono::steady_clock::now(); now < until; now = std::chrono::steady_clock::now()) {
        const auto wait = std::min<std::chrono::milliseconds>(std::chrono::seconds(1), std::chrono::ceil<std::chrono::milliseconds>(until - now));
        const auto count = stream->read(buffer, wait);
        if (count) {
            file.write(reinterpret_cast<const char*>(buffer.data()), static_cast<std::streamsize>(*count));
            if (!file) {
                std::cerr << "The file could not be written after " << written << " bytes.\n";
                return exit_failure;
            }
            written += *count;
        } else if (count.error() != qvntuner::StreamEnd::idle) {
            std::cerr << (count.error() == qvntuner::StreamEnd::too_slow ? "The channel was cut off: the file did not keep up with it.\n" : "The channel ended.\n");
            status = exit_failure;
            break;
        }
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
