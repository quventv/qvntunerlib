#pragma once

#include "adapters/satip/satip_c.h"
#include "domain/transport_packet.hpp"

#include <vector>

#include <cstddef>
#include <cstdint>

namespace qvn::adapters {

/// @brief Copies one bounded packet batch during a C ABI callback.
class SatIpPacketBatch final {
public:
    /// @brief The maximum accepted bytes from a raw viewer or client callback.
    static constexpr std::uint64_t maximum = 16 * 1024 * 1024;
    /// @brief Receives a borrowed whole-packet batch; malformed or repeated callbacks are refused.
    /// @param context The SatIpPacketBatch the call fills.
    /// @param bytes The packets, borrowed during the call.
    /// @param size The number of bytes.
    static void QVN_SI_CALL receive(void* context, const std::uint8_t* bytes, std::uint64_t size) noexcept
    {
        auto& self = *static_cast<SatIpPacketBatch*>(context);
        if (self.received_ || !bytes || size == 0 || size > maximum || size % domain::transport_packet_size != 0) {
            self.failed_ = true;
            return;
        }
        self.received_ = true;
        try { self.bytes.assign(bytes, bytes + static_cast<std::size_t>(size)); }
        catch (...) { self.failed_ = true; }
    }
    /// @brief Determines whether the call supplied a valid batch.
    /// @return True when one batch arrived and it was whole.
    [[nodiscard]] bool valid() const noexcept { return received_ && !failed_; }
    /// @brief The bytes copied into the receiver's own allocator.
    std::vector<std::uint8_t> bytes;
private:
    bool received_ = false;
    bool failed_ = false;
};

} // namespace qvn::adapters
