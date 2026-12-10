#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <span>
#include <vector>

#include "application/tuner.hpp"
#include "domain/transport_packet.hpp"

namespace qvn::adapters {

/// @brief Reads the services a transport stream announces, with their channel numbers and descriptions, from its packets.
/// @details One reader reads one stream: it is fed packets until it is complete, and then asked for the services. A reader of
/// packets held in memory is `read`; a reader of a file feeds packet by packet and stops when the reader is complete.
class TsServiceReader final {
public:
    /// @brief The most packets a stream is read for; the tables repeat, so a stream that has not given them by then never will.
    static constexpr std::size_t most_packets = 400'000;

    /// @brief Makes a reader that has seen nothing.
    TsServiceReader();

    /// @brief Destroys the reader.
    ~TsServiceReader();

    TsServiceReader(const TsServiceReader&) = delete;
    TsServiceReader& operator=(const TsServiceReader&) = delete;

    /// @brief Takes one packet; a packet without the sync byte is dropped.
    /// @param packet The packet.
    void feed(std::span<const std::uint8_t, domain::transport_packet_size> packet);

    /// @brief Tells whether the tables a reading needs have all been seen.
    /// @return `true` once the descriptions, the channel numbers and the programme maps are in.
    [[nodiscard]] bool complete() const noexcept;

    /// @brief Gets the services the packets so far announce.
    /// @return The services with their channel numbers and descriptions; `TunerError::no_signal` when no description table was seen.
    [[nodiscard]] std::expected<std::vector<application::ScannedService>, application::TunerError> services();

    /// @brief Feeds whole transport packets held in memory, up to `most_packets`, until the reader is complete, and gives the services.
    /// @param packets The bytes; a last partial packet is ignored.
    /// @return The services, as `services` gives them.
    [[nodiscard]] std::expected<std::vector<application::ScannedService>, application::TunerError> read(std::span<const std::uint8_t> packets);

private:
    class Tables;
    std::unique_ptr<Tables> tables_;
};

} // namespace qvn::adapters