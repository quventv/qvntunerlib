/// @file Uses the C++ interface of an installed package.
#include <cstddef>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <ios>
#include <iostream>
#include <memory>
#include <string_view>
#include <vector>

#include <qvntuner/catalog.hpp>
#include <qvntuner/qvntuner.hpp>
#include <qvntuner/server.hpp>

namespace {

/// @brief The size of a transport packet.
constexpr std::size_t packet_size = 188;
/// @brief How many packets the recording holds.
constexpr int packets = 64;

/// @brief Writes the lines of the library to the standard error, where the reason of a refusal is told.
class ErrorSink final : public qvntuner::LogSink {
public:
    /// @inheritdoc
    void write(Level, std::string_view message) noexcept override
    {
        std::fprintf(stderr, "%.*s\n", static_cast<int>(message.size()), message.data());
    }
};

/// @brief Writes a stream of null packets, which a recording backend takes for a tuner.
/// @param file The file.
/// @return `true` when it was written; otherwise `false`.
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

/// @brief Lists the backends the bridges of the package bring on this system.
/// @return The names.
std::vector<std::string_view> expected_backends()
{
    std::vector<std::string_view> names;
#if defined(QVN_EXPECT_TSDUCK)
    names.emplace_back("tsduck");
#endif
#if defined(QVN_EXPECT_SATIP)
    names.emplace_back("satip");
#endif
    return names;
}

} // namespace

/// @brief Opens a session on a recording and serves it through the installed library.
/// @param argc The number of arguments.
/// @param argv The folder the recording is written to, as the first.
/// @return 0 when the library answers as its header says; otherwise 1.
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
    // A loaded bridge makes its backend held.
    for (const std::string_view brought : expected_backends()) {
        if (!catalog.holds(brought)) {
            std::cerr << "The catalog does not hold the backend " << brought << ", which a bridge of the package brings.\n";
            return 1;
        }
    }
    const auto recording = std::filesystem::path(argc > 1 ? argv[1] : ".") / "consumer.ts";
    if (!write_recording(recording)) {
        std::cerr << "The recording could not be written.\n";
        return 1;
    }
    qvntuner::Options options;
    options.backend = "recording";
    options.source = recording.string();
    options.log = std::make_shared<ErrorSink>();
    auto session = catalog.open(options);
    if (!session) {
        std::cerr << "The catalog opened no session on a recording: " << qvntuner::code_of(session.error()) << '\n';
        return 1;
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