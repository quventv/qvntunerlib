#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "../hdhomerun/hdhomerun_wire_fixture.hpp"
#include "delivery/hdhomerun_discovery_responder.hpp"
#include "delivery/udp_socket.hpp"
#include "recording_diagnostics.hpp"
#include "refusal.hpp"
#include "udp_exchange.hpp"

using namespace qvn::delivery;
using Catch::Matchers::ContainsSubstring;

namespace {

/// @brief The request every client broadcasts.
const auto& any_tuner = qvn::testing::HdHomeRunWireFixture::any_tuner;

/// @brief Holds a responder with the codec it answers by, the lines it writes and a client socket.
struct Rig {
    /// @brief Makes a rig that keeps every line.
    Rig() { diagnostics->take_from(qvn::application::DiagnosticLevel::trace); }

    /// @brief Gets the text of every line the responder wrote, the message of each on a line of its own.
    [[nodiscard]] std::string written() const
    {
        std::string text;
        for (const auto& line : diagnostics->lines()) { text += line.message + "\n"; }
        return text;
    }

    /// @brief Sends a discovery request and waits for the response of the responder, whatever else reaches the client.
    /// @param port The responder port.
    /// @param datagram The test request.
    /// @param wait The response deadline in milliseconds.
    /// @return The received datagram, or none at the deadline.
    std::optional<std::vector<std::uint8_t>> ask(std::uint16_t port, const std::vector<std::uint8_t>& datagram, int wait = 3000)
    {
        const auto responder_address = UdpAddresses().address("127.0.0.1", port).value();
        client.send(datagram, responder_address);
        return qvn::testing::receive_from(client, responder_address, std::chrono::milliseconds(wait));
    }

    /// @brief Keeps the lines the responder writes.
    std::shared_ptr<qvn::testing::RecordingDiagnostics> diagnostics = std::make_shared<qvn::testing::RecordingDiagnostics>();
    /// @brief The device the responder answers for.
    HdHomeRunDiscovery codec{0x10AB12CD, 2};
    /// @brief The responder under test.
    HdHomeRunDiscoveryResponder responder{codec, 5004, diagnostics};
    /// @brief The socket the cases ask from.
    UdpSocket client;
};

} // namespace

TEST_CASE("A client that asks for any tuner is told where the device is", "[delivery][discovery][socket]")
{
    Rig rig;
    REQUIRE(rig.client.bind("127.0.0.1", 0).has_value());
    const auto port = rig.responder.start("127.0.0.1", 0);
    REQUIRE(port.has_value());

    const auto reply = rig.ask(*port, any_tuner);

    REQUIRE(reply.has_value());
    const std::string address = "http://127.0.0.1:5004";
    std::vector<std::uint8_t> payload{0x01, 4, 0, 0, 0, 1, 0x02, 4, 0x10, 0xAB, 0x12, 0xCD, 0x10, 1, 2, 0x2A, 21};
    REQUIRE(address.size() == 21);
    payload.insert(payload.end(), address.begin(), address.end());
    CHECK(*reply == qvn::testing::HdHomeRunWireFixture().frame(3, payload));
}

TEST_CASE("A stranger's datagram gets no reply, and the next request is still answered", "[delivery][discovery][socket]")
{
    Rig rig;
    REQUIRE(rig.client.bind("127.0.0.1", 0).has_value());
    const auto port = rig.responder.start("127.0.0.1", 0).value();
    auto flipped = any_tuner;
    flipped[5] ^= 0x01;

    CHECK_FALSE(rig.ask(port, flipped, 300).has_value());
    CHECK_FALSE(rig.ask(port, {}, 300).has_value());
    CHECK_FALSE(rig.ask(port, std::vector<std::uint8_t>(2048, 0xFF), 300).has_value());
    CHECK_FALSE(rig.ask(port, rig.codec.reply("http://127.0.0.1:5004").value(), 300).has_value());

    CHECK(rig.ask(port, any_tuner).has_value());
}

TEST_CASE("A datagram another socket sends to the client is never taken for the reply of the responder", "[delivery][discovery][socket]")
{
    Rig rig;
    const auto client_port = rig.client.bind("127.0.0.1", 0);
    REQUIRE(client_port.has_value());
    const auto port = rig.responder.start("127.0.0.1", 0).value();
    UdpSocket intruder;
    REQUIRE(intruder.bind("127.0.0.1", 0).has_value());
    const auto late = rig.codec.reply("http://192.0.2.7:81").value();
    const auto client_address = UdpAddresses().address("127.0.0.1", *client_port).value();
    auto flipped = any_tuner;
    flipped[5] ^= 0x01;

    REQUIRE(intruder.send(late, client_address));
    CHECK_FALSE(rig.ask(port, flipped, 300).has_value());
    REQUIRE(intruder.send(late, client_address));
    const auto reply = rig.ask(port, any_tuner);

    REQUIRE(reply.has_value());
    CHECK(*reply == rig.codec.reply("http://127.0.0.1:5004").value());
    CHECK(*reply != late);
}

TEST_CASE("Requests past the answer budget get no reply, and a stranger's datagram spends none of it", "[delivery][discovery][socket]")
{
    Rig rig;
    REQUIRE(rig.client.bind("127.0.0.1", 0).has_value());
    HdHomeRunDiscoveryResponder bounded{rig.codec, 5004, rig.diagnostics, qvn::application::RateWindow{2, std::chrono::hours(1)}};
    const auto port = bounded.start("127.0.0.1", 0).value();
    auto flipped = any_tuner;
    flipped[5] ^= 0x01;

    CHECK_FALSE(rig.ask(port, flipped, 300).has_value());
    CHECK(rig.ask(port, any_tuner).has_value());
    CHECK_FALSE(rig.ask(port, flipped, 300).has_value());
    CHECK(rig.ask(port, any_tuner).has_value());
    CHECK_FALSE(rig.ask(port, any_tuner, 300).has_value());
    CHECK_FALSE(rig.ask(port, any_tuner, 300).has_value());

    bounded.stop();
    CHECK_THAT(rig.written(), ContainsSubstring("past the answer budget"));
}

TEST_CASE("A discovery port that is taken is reported, and a malformed address binds nothing", "[delivery][discovery][socket]")
{
    Rig rig;
    const auto port = rig.responder.start("127.0.0.1", 0).value();
    HdHomeRunDiscoveryResponder second{rig.codec, 5004, rig.diagnostics};
    HdHomeRunDiscoveryResponder third{rig.codec, 5004, rig.diagnostics};

    CHECK(refusal_of(second.start("127.0.0.1", port)) == FrontendError::bind_failed);
    CHECK(refusal_of(third.start("not an address", 0)) == FrontendError::bind_failed);
    CHECK(refusal_of(rig.responder.start("127.0.0.1", 0)) == FrontendError::already_started);
    rig.responder.stop();
    CHECK_THAT(rig.written(), ContainsSubstring("could not bind"));
}

TEST_CASE("A stopped responder gives its port back and can start again", "[delivery][discovery][socket]")
{
    Rig rig;
    REQUIRE(rig.client.bind("127.0.0.1", 0).has_value());
    const auto port = rig.responder.start("127.0.0.1", 0).value();

    rig.responder.stop();
    rig.responder.stop();

    CHECK_FALSE(rig.ask(port, any_tuner, 300).has_value());
    const auto again = rig.responder.start("127.0.0.1", port);
    REQUIRE(again.has_value());
    CHECK(rig.ask(*again, any_tuner).has_value());
}

TEST_CASE("An oversized UDP discovery datagram is discarded whole and the next one is received", "[delivery][discovery][socket]")
{
    UdpSocket reader;
    UdpSocket writer;
    const auto port = reader.bind("127.0.0.1", 0);
    const auto writer_port = writer.bind("127.0.0.1", 0);
    REQUIRE(port);
    REQUIRE(writer_port);
    const auto destination = UdpAddresses().address("127.0.0.1", *port);
    const auto writer_address = UdpAddresses().address("127.0.0.1", *writer_port);
    REQUIRE(destination);
    REQUIRE(writer_address);
    REQUIRE(writer.send(std::vector<std::uint8_t>(2049, 0), *destination));
    CHECK_FALSE(qvn::testing::receive_from(reader, *writer_address, std::chrono::milliseconds(1000)));
    REQUIRE(writer.send(any_tuner, *destination));
    const auto received = qvn::testing::receive_from(reader, *writer_address, std::chrono::milliseconds(1000));
    REQUIRE(received);
    CHECK(*received == any_tuner);
}

TEST_CASE("The UDP helper refuses invalid address strings and impossible wait or packet lengths", "[delivery][discovery][socket]")
{
    CHECK_FALSE(UdpAddresses().address(std::string("127.0.0.1\0tail", 14), 1));
    UdpSocket socket;
    sockaddr_in sender{};
    CHECK_FALSE(socket.receive(-1, sender));
    const auto destination = UdpAddresses().address("127.0.0.1", 1);
    REQUIRE(destination);
    CHECK_FALSE(socket.send(std::vector<std::uint8_t>(65508), *destination));
}

TEST_CASE("The responder answers and stops cleanly, and no line is lost to a formatting failure", "[delivery][discovery][socket]")
{
    Rig rig;
    REQUIRE(rig.client.bind("127.0.0.1", 0));
    const auto port = rig.responder.start("127.0.0.1", 0);
    REQUIRE(port);
    CHECK(rig.ask(*port, any_tuner).has_value());
    CHECK(rig.ask(*port, any_tuner).has_value());
    CHECK_NOTHROW(rig.responder.stop());
    CHECK(rig.diagnostics->lost() == 0);
    CHECK(rig.diagnostics->count(qvn::application::DiagnosticLevel::info, "discovery.stopped") == 1);
}