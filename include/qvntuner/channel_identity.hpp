#pragma once

/// @file
/// @brief Defines the identity of a service, which a re-scan does not change, unlike the number the line-up gives the channel.

#include <cstdint>
#include <expected>
#include <string>
#include <string_view>

#include "qvntuner/error.hpp"
#include "qvntuner/export.hpp"

namespace qvntuner {

/// @brief Names a service by what the broadcast says: the original network, the transport stream and the service.
/// @details The three numbers are the ones `Channel` carries. Two channels of one line-up may carry one identity when the network numbers a
/// service twice; a lookup by identity then gives the one with the lowest number.
struct ChannelIdentity {
    /// @brief The identifier of the original network.
    std::uint16_t original_network;
    /// @brief The identifier of the transport stream.
    std::uint16_t transport_stream;
    /// @brief The identifier of the service within its transport stream.
    std::uint16_t service;

    /// @brief Compares two identities.
    /// @param left The first identity.
    /// @param right The second identity.
    /// @return `true` if the three numbers are equal.
    [[nodiscard]] friend bool operator==(const ChannelIdentity& left, const ChannelIdentity& right) noexcept = default;
};

/// @brief Reads an identity from its text, `<onid>.<tsid>.<sid>`, each number of one to five decimal digits with a value from 0 to 65535, without sign or space; leading zeros count as digits, so `00001` is read and `000001` is not.
/// @param text The text.
/// @return The identity, or `Error::invalid_channel_identity` for any other text.
[[nodiscard]] QVNTUNER_API std::expected<ChannelIdentity, Error> parse_channel_identity(std::string_view text) noexcept;

/// @brief Writes an identity in the form `parse_channel_identity` reads back.
/// @param identity The identity.
/// @return The text.
[[nodiscard]] QVNTUNER_API std::string to_string(const ChannelIdentity& identity);

} // namespace qvntuner
