#pragma once

#include <cstddef>
#include <cstdint>
#include <span>

namespace qvn::adapters {

/// @brief Checks packet boundaries at a transport input.
class PacketBatch final {
public:
    /// @brief Determines whether a batch contains whole, aligned transport packets.
    /// @param bytes The bytes received.
    /// @return True for an empty batch or a whole batch with a sync byte at each boundary.
    [[nodiscard]] bool aligned(std::span<const std::uint8_t> bytes) const noexcept;
};

} // namespace qvn::adapters
