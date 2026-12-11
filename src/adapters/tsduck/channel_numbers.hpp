#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <tuple>

namespace ts { class NIT; }

namespace qvn::adapters {

/// @brief Reads the channel numbers a network information table gives to services.
/// @details Only descriptor 0x83 under the private data specifier of EACEM, NorDig or UK DTG numbers a service. An entry that is not
/// marked visible gives no number and marks its service hidden.
class ChannelNumbers final {
public:
    /// @brief Takes the entries of a table.
    /// @param table The network information table; an invalid one is passed over.
    void read(const ts::NIT& table);

    /// @brief Tells whether a valid table was read.
    /// @return `true` once one was.
    [[nodiscard]] bool seen() const noexcept { return seen_; }

    /// @brief Gets the number a visible entry gives to a service.
    /// @param original_network The original network id of the service.
    /// @param transport_stream The transport stream id of the service.
    /// @param service The service id.
    /// @return The number as the descriptor holds it, or nothing when no visible entry names the service; the last one read wins.
    [[nodiscard]] std::optional<int> number_of(std::uint16_t original_network, std::uint16_t transport_stream, std::uint16_t service) const;

    /// @brief Tells whether the table names a service only as hidden.
    /// @param original_network The original network id of the service.
    /// @param transport_stream The transport stream id of the service.
    /// @param service The service id.
    /// @return `true` when an entry marks the service hidden and no entry marks it visible.
    [[nodiscard]] bool hidden(std::uint16_t original_network, std::uint16_t transport_stream, std::uint16_t service) const;

private:
    using Key = std::tuple<std::uint16_t, std::uint16_t, std::uint16_t>;

    std::map<Key, int> numbers_;
    std::set<Key> hidden_;
    bool seen_ = false;
};

} // namespace qvn::adapters
