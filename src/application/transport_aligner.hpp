#pragma once

#include <algorithm>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>
#include <vector>

#include "domain/transport_packet.hpp"

namespace qvn::application {

/// @brief Cuts a byte stream into transport packets, resyncing after a loss.
/// @details Out of sync, a packet starts at a 0x47 byte that has another one packet on. Skipped bytes are counted.
class TransportAligner final {
public:
    /// @brief The size of a transport packet.
    static constexpr std::size_t packet_size = domain::transport_packet_size;

    /// @brief Takes in bytes and hands over every packet they complete.
    /// @tparam Sink A callable taking a `std::span<const std::uint8_t>` of one whole packet.
    /// @param bytes Bytes to take in.
    /// @param sink Takes each packet; the span is valid during the call.
    template <typename Sink>
        requires std::invocable<Sink&, std::span<const std::uint8_t>>
    void feed(std::span<const std::uint8_t> bytes, Sink& sink)
    {
        // Only the bytes a started packet needs are copied.
        while (!held_.empty() && !bytes.empty()) {
            const std::size_t taken = (std::min)(packet_size + 1 - held_.size(), bytes.size());
            held_.insert(held_.end(), bytes.begin(), bytes.begin() + static_cast<std::ptrdiff_t>(taken));
            bytes = bytes.subspan(taken);
            const std::size_t used = scan(std::span<const std::uint8_t>(held_), sink);
            held_.erase(held_.begin(), held_.begin() + static_cast<std::ptrdiff_t>(used));
        }
        if (!held_.empty()) { return; }
        const std::size_t used = scan(bytes, sink);
        held_.assign(bytes.begin() + static_cast<std::ptrdiff_t>(used), bytes.end());
    }

    /// @brief Hands over the packet held back.
    /// @tparam Sink A callable taking a `std::span<const std::uint8_t>` of one whole packet.
    /// @param sink Takes the packet.
    template <typename Sink>
        requires std::invocable<Sink&, std::span<const std::uint8_t>>
    void finish(Sink& sink)
    {
        if (held_.size() >= packet_size && held_.front() == sync_byte) { sink(std::span<const std::uint8_t>(held_.data(), packet_size)); }
        held_.clear();
    }

    /// @brief Gets the skipped byte count.
    /// @return The count.
    [[nodiscard]] std::uint64_t skipped_bytes() const noexcept { return skipped_; }

private:
    /// @brief The byte that starts a packet.
    static constexpr std::uint8_t sync_byte = domain::transport_sync_byte;

    /// @brief Hands over the packets starting in the bytes.
    /// @tparam Sink A callable taking a `std::span<const std::uint8_t>` of one whole packet.
    /// @param data The bytes.
    /// @param sink Takes each packet.
    /// @return Bytes read; the rest are kept for the next call.
    template <typename Sink>
    std::size_t scan(std::span<const std::uint8_t> data, Sink& sink)
    {
        std::size_t at = 0;
        while (at < data.size()) {
            if (data[at] != sync_byte) {
                ++skipped_;
                ++at;
                synced_ = false;
                continue;
            }
            const std::size_t left = data.size() - at;
            if (left < packet_size || (!synced_ && left < packet_size + 1)) { break; }
            if (!synced_ && data[at + packet_size] != sync_byte) {
                ++skipped_;
                ++at;
                continue;
            }
            sink(data.subspan(at, packet_size));
            synced_ = true;
            at += packet_size;
        }
        return at;
    }

    /// @brief The bytes of a packet that started and did not end.
    std::vector<std::uint8_t> held_;
    /// @brief The bytes skipped.
    std::uint64_t skipped_ = 0;
    /// @brief Whether the last packet was handed over, so that the next one is expected at once.
    bool synced_ = false;
};

} // namespace qvn::application