// Uses the C++ interface of an installed package.
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <vector>

#include <qvntuner/catalog.hpp>
#include <qvntuner/qvntuner.hpp>
#include <qvntuner/server.hpp>

namespace {

/// @brief The status that tells ctest the case did not run, not that it passed.
constexpr int skipped = 77;
constexpr std::size_t packet_size = 188;
constexpr int packets = 64;

/// @brief Writes a stream of null packets, which a recording backend takes for a tuner.
bool write_recording(const std::filesystem::path& file)
{
    std::vector<char> packet(packet_size, static_cast<char>(0xFF));
    packet[0] = 0x47;
    packet[1] = 0x1F;
    packet[2] = static_cast<char>(0xFF);
    packet[3] = 0x10;
    std::ofstream out(file, std::ios::binary);
    for (int each = 0; each < packets; ++each) { out.write(packet.data(), static_cast<std::streamsize>(packet.size())); }
    return static_cast<bool>(out);
}

} // namespace

int main(int argc, char** argv)
{
    const qvntuner::BackendCatalog catalog;
    qvntuner::Options unlisted;
    unlisted.backend = "no such backend";
    const auto refused = catalog.open(unlisted);
    if (refused || refused.error() != qvntuner::Error::unknown_backend) {
        std::cerr << "A name the catalog does not hold was not refused as unknown.\n";
        return 1;
    }
    const auto recording = std::filesystem::path(argc > 1 ? argv[1] : ".") / "consumer.ts";
    if (!write_recording(recording)) {
        std::cerr << "The recording could not be written.\n";
        return 1;
    }
    qvntuner::Options options;
    options.backend = "recording";
    options.source = recording.string();
    auto session = catalog.open(options);
    if (!session) {
        std::cout << "This machine reads no recording: " << qvntuner::code_of(session.error()) << "; the server was not started.\n";
        return skipped;
    }
    qvntuner::ServerOptions served;
    served.listen = "127.0.0.1";
    served.port = 0;
    served.api_port = 0;
    const auto server = qvntuner::Server::start(*session, served);
    if (!server) {
        std::cerr << "The server did not start: " << qvntuner::code_of(server.error()) << '\n';
        return 1;
    }
    if (server->port() == 0 || server->api_port() == 0) {
        std::cerr << "The server did not report the ports it was given.\n";
        return 1;
    }
    std::cout << "qvntuner " << qvntuner::version() << ", served on ports " << server->port() << " and " << server->api_port() << '\n';
    return 0;
}