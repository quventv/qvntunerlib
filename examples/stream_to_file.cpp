/// Records a channel to a file for a number of seconds.
///
/// stream_to_file [--backend <name>] [--source <device>] [--data <folder>] <channel> <file> <seconds>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <string>

#include "example_options.hpp"

int main(int argc, char** argv)
{
    const ExampleArguments arguments(argc, argv);
    if (arguments.rest.size() != 3) {
        std::cerr << "usage: stream_to_file <channel> <file> <seconds>\n";
        return 2;
    }
    auto session = arguments.open();
    auto stream = session.open_channel(static_cast<std::uint32_t>(std::stoul(arguments.rest[0])));
    if (!stream) {
        std::cerr << "The channel did not open: " << qvntuner::code_of(stream.error()) << '\n';
        return 1;
    }
    std::ofstream file(arguments.rest[1], std::ios::binary);
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(std::stoul(arguments.rest[2]));
    std::size_t written = 0;
    while (std::chrono::steady_clock::now() < until) {
        const auto bytes = stream->read(std::chrono::seconds(1));
        if (bytes) {
            file.write(reinterpret_cast<const char*>(bytes->data()), static_cast<std::streamsize>(bytes->size()));
            written += bytes->size();
        } else if (bytes.error() != qvntuner::StreamEnd::idle) {
            std::cerr << "The channel ended.\n";
            break;
        }
    }
    std::cout << written << " bytes written\n";
    return 0;
}
