#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>
#include <semaphore>
#include <stop_token>
#include <thread>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "application/tuned_channel_streams.hpp"

using namespace qvn;
using namespace std::chrono_literals;

namespace {

/// @brief The size of a transport packet.
constexpr std::size_t packet_size = 188;

/// @brief A sequence of bytes.
using Bytes = std::vector<std::uint8_t>;

/// @brief A source that publishes only when a case says so.
class PacedSource final : public application::MultiplexStream {
public:
    /// @brief Makes the source.
    /// @param packets Where the packets go.
    /// @param active Set to the fan-out while the source runs.
    /// @param starts Counts the starts.
    /// @param stops Counts the stops.
    PacedSource(application::PacketFanOut& packets, application::PacketFanOut*& active, unsigned& starts, unsigned& stops)
        : packets_(packets), active_(active), starts_(starts), stops_(stops) {}
    /// @brief Stops the source.
    ~PacedSource() override { stop(); }

    /// @inheritdoc
    std::expected<void, application::TunerError> start(const domain::Multiplex&) override
    {
        active_ = &packets_; ++starts_; running_ = true; return {};
    }
    /// @inheritdoc
    void stop() noexcept override
    {
        if (running_) { running_ = false; ++stops_; active_ = nullptr; packets_.close(); }
    }

private:
    /// @brief Where the packets go.
    application::PacketFanOut& packets_;
    /// @brief Set to the fan-out while the source runs.
    application::PacketFanOut*& active_;
    /// @brief Counts the starts.
    unsigned& starts_;
    /// @brief Counts the stops.
    unsigned& stops_;
    /// @brief Whether the source runs.
    bool running_ = false;
};

/// @brief A filter that keeps every packet, since the fixture source has exactly one service.
class SelectedPackets final : public application::ServiceFilter {
public:
    /// @inheritdoc
    void filter(std::span<const std::uint8_t> packets, Bytes& kept) override { kept.insert(kept.end(), packets.begin(), packets.end()); }
};

/// @brief A reception that makes paced sources.
class PacedFactory final : public application::ReceptionFactory {
public:
    /// @inheritdoc
    std::unique_ptr<application::MultiplexStream> stream(std::size_t, application::PacketFanOut& packets) override
    { return std::make_unique<PacedSource>(packets, active, starts, stops); }

    /// @inheritdoc
    std::unique_ptr<application::ServiceFilter> filter(domain::ServiceId) override { return std::make_unique<SelectedPackets>(); }

    /// @brief The fan-out of the source that runs, or null.
    application::PacketFanOut* active = nullptr;
    /// @brief The starts.
    unsigned starts = 0;
    /// @brief The stops.
    unsigned stops = 0;
};

/// @brief Makes no identifier of a recording.
class NoRecordingIds final : public application::RecordingLeaseIds {
public:
    /// @inheritdoc
    std::optional<std::array<std::uint8_t, 16>> next() override { return std::nullopt; }
};

/// @brief Makes a packet.
/// @param sequence The sequence number the packet carries.
/// @return The packet.
Bytes sample(unsigned sequence)
{
    Bytes packet(packet_size, static_cast<std::uint8_t>(sequence));
    packet[0] = 0x47; packet[1] = 0x01; packet[2] = 0x10;
    packet[3] = static_cast<std::uint8_t>(0x10 | (sequence & 0x0f));
    return packet;
}

} // namespace

TEST_CASE("A slow viewer loses its bounded subscription while a fast viewer receives every packet and releases the tuner", "[application][channels][slow-consumer]")
{
    const auto carrier = std::make_shared<domain::TerrestrialMultiplex>(domain::Frequency::from_hertz(546000000).value(), 8000000, std::nullopt);
    application::Lineup lineup;
    lineup.replace({{{application::ScannedService{1, 1, domain::ServiceId(1), std::nullopt, "Fixture"}, 1}, carrier}});
    application::MultiplexSharing sharing(1, 200ms);
    PacedFactory factory;
    NoRecordingIds ids;
    application::TunedChannelStreams streams(lineup, sharing, factory, ids, packet_size * 2);
    auto slow = streams.open(1);
    auto fast = streams.open(1);
    REQUIRE(slow.has_value());
    REQUIRE(fast.has_value());
    REQUIRE(factory.active != nullptr);
    CHECK(factory.starts == 1);
    auto& fanout = *factory.active;
    // The next packet exceeds the subscriber bound.
    for (unsigned at = 0; at < 2; ++at) {
        fanout.publish(sample(at));
        REQUIRE((*fast)->read(100ms).value() == sample(at));
        CHECK(fanout.readers() == 2);
    }
    fanout.publish(sample(2));
    REQUIRE((*fast)->read(100ms).value() == sample(2));
    CHECK(fanout.readers() == 1);
    auto cutoff = (*slow)->read(100ms);
    REQUIRE_FALSE(cutoff.has_value());
    CHECK(cutoff.error() == application::StreamEnd::too_slow);
    slow->reset();
    CHECK(factory.stops == 0);

    std::counting_semaphore<128> room{1};
    {
        const std::jthread producer([&](const std::stop_token& stop) {
            const std::stop_callback wake(stop, [&] { room.release(); });
            for (unsigned at = 3; at <= 100; ++at) {
                room.acquire();
                if (stop.stop_requested()) { return; }
                fanout.publish(sample(at));
            }
        });
        for (unsigned at = 3; at <= 100; ++at) {
            const auto received = (*fast)->read(500ms);
            REQUIRE(received.has_value());
            CHECK(*received == sample(at));
            room.release();
        }
    }
    CHECK(factory.starts == 1);
    CHECK(factory.stops == 0);
    auto witness = sharing.lease<application::RecordingClaim>(application::MultiplexKeyReader().read(*carrier));
    REQUIRE(witness.has_value());
    CHECK_FALSE(sharing.last(*witness));
    fast->reset();
    CHECK(sharing.last(*witness));
    CHECK(factory.stops == 1);
    witness = std::unexpected(application::LeaseError::tuner_busy);
    CHECK_FALSE(sharing.locked_to(0).has_value());
    CHECK(sharing.reserve().has_value());
}
