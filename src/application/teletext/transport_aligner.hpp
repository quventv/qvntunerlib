#pragma once

#include <algorithm>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>
#include <vector>

#include "domain/transport_packet.hpp"

namespace qvn::application::teletext {

/// @brief Cuts a byte stream into the packets of an MPEG transport stream, finding its sync again after a loss.
/// @details Out of sync, a packet is taken at a byte 0x47 only when the byte one packet on is also 0x47; once in sync,
/// each next packet is taken at its sync byte as it completes. Bytes that start no packet are skipped and counted. Bytes
/// that arrive whole packets at a time are read where they lie and only a started packet is copied.
class TransportAligner final {
public:
    /// @brief The size of a transport packet.
    static constexpr std::size_t packet_size = domain::transport_packet_size;

    /// @brief Takes in bytes and hands over every packet they complete.
    /// @tparam Sink A callable taking a `std::span<const std::uint8_t>` of one whole packet.
    /// @param bytes The bytes, of any size and alignment.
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

    /// @brief Hands over the packet held back, as when the stream ends.
    /// @tparam Sink A callable taking a `std::span<const std::uint8_t>` of one whole packet.
    /// @param sink Takes the packet.
    template <typename Sink>
        requires std::invocable<Sink&, std::span<const std::uint8_t>>
    void finish(Sink& sink)
    {
        if (held_.size() >= packet_size && held_.front() == sync_byte) { sink(std::span<const std::uint8_t>(held_.data(), packet_size)); }
        held_.clear();
    }

    /// @brief Gets how many bytes were skipped because they started no packet.
    /// @return The count.
    [[nodiscard]] std::uint64_t skipped_bytes() const noexcept { return skipped_; }

private:
    static constexpr std::uint8_t sync_byte = domain::transport_sync_byte;

    /// @brief Hands over the packets that start in the bytes and stops where a decision needs bytes not yet given.
    /// @return The number of bytes read; those after it start at a sync byte and are kept for the next call.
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

    std::vector<std::uint8_t> held_;
    std::uint64_t skipped_ = 0;
    bool synced_ = false;
};

} // namespace qvn::application::teletext