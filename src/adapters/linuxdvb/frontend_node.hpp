#pragma once

#include <cstddef>
#include <optional>
#include <string_view>

namespace qvn::adapters::linuxdvb {

/// @brief Names a frontend of the Linux DVB interface by its adapter and its position on the adapter.
struct FrontendNode {
    /// @brief The adapter number.
    std::size_t adapter;
    /// @brief The frontend number on the adapter.
    std::size_t frontend;

    /// @brief The most digits an adapter or frontend number takes.
    static constexpr std::size_t max_digits = 3;

    /// @brief Reads the node a tuner name gives.
    /// @param name A text of the form `/dev/dvb/adapter<N>/frontend<M>`, each number of one to three digits.
    /// @return The node, or nothing for any other text.
    [[nodiscard]] static std::optional<FrontendNode> parse(std::string_view name);

    /// @brief Compares two nodes.
    /// @param left The first node.
    /// @param right The second node.
    /// @return `true` if both numbers are equal; otherwise, `false`.
    [[nodiscard]] friend bool operator==(const FrontendNode& left, const FrontendNode& right) noexcept = default;
};

} // namespace qvn::adapters::linuxdvb
