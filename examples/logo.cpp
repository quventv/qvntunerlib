#include <cstdint>
#include <expected>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <vector>

#include "example_options.hpp"

namespace {

/// @brief What `--help` shows for this example.
constexpr ExampleUsage usage{"logo",
    "Keeps an image as the logo of a service, reads it back and removes it. A service that already has a logo is refused, so that no logo is lost. "
    "The image is a PNG, a JPEG or a WebP of at most 262144 bytes.",
    "<identity> <image>"};

/// @brief Reads a whole file.
/// @param path The file.
/// @return Its bytes, or the message that says the file could not be read.
std::expected<std::vector<std::uint8_t>, std::string> read_file(const std::string& path)
{
    std::ifstream file(path, std::ios::binary);
    if (!file) { return std::unexpected("The file " + path + " could not be opened."); }
    std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    if (file.bad()) { return std::unexpected("The file " + path + " could not be read."); }
    return bytes;
}

/// @brief Writes, reads and removes the logo.
/// @param arguments The command line.
/// @return The exit status.
int keep_logo(const ExampleArguments& arguments)
{
    if (arguments.rest.size() != 2) {
        std::cerr << "Two arguments are needed.\n" << usage.line() << '\n';
        return exit_usage;
    }
    const auto identity = qvntuner::parse_channel_identity(arguments.rest.front());
    if (!identity) {
        std::cerr << "The identity '" << arguments.rest.front() << "' is refused: " << qvntuner::code_of(identity.error()) << '\n';
        return exit_usage;
    }
    const auto image = read_file(arguments.rest[1]);
    if (!image) {
        std::cerr << image.error() << '\n';
        return exit_usage;
    }
    auto session = arguments.open();
    if (!session) {
        std::cerr << session.error() << '\n';
        return exit_failure;
    }
    if (session->channel_logo(*identity)) {
        std::cerr << "The service already has a logo; it is left as it is.\n";
        return exit_failure;
    }
    const auto stored = session->set_channel_logo(*identity, *image);
    if (!stored) {
        std::cerr << "The logo was refused: " << qvntuner::code_of(stored.error()) << '\n';
        return exit_failure;
    }
    std::cout << "stored " << stored->size << " bytes, version " << stored->version << '\n';
    const auto held = session->channel_logo(*identity);
    if (!held) {
        std::cerr << "The logo could not be read back: " << qvntuner::code_of(held.error()) << '\n';
        return exit_failure;
    }
    std::cout << "read back " << held->bytes.size() << " bytes, " << (held->bytes == *image ? "identical" : "different") << '\n';
    if (const auto removed = session->remove_channel_logo(*identity); !removed) {
        std::cerr << "The logo could not be removed: " << qvntuner::code_of(removed.error()) << '\n';
        return exit_failure;
    }
    std::cout << "removed; the archive now says " << qvntuner::code_of(session->channel_logo(*identity).error()) << '\n';
    return 0;
}

} // namespace

int main(int argc, char** argv)
{
    return run_example(argc, argv, usage, keep_logo);
}