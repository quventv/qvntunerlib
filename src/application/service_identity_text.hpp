#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <format>
#include <optional>
#include <string>
#include <string_view>

#include "application/decimal_text.hpp"
#include "domain/service_identity.hpp"

namespace qvn::application {

/// @brief Reads and writes the identity of a service as `<onid>.<tsid>.<sid>`, the form a path and a request of the native interface carry.
class ServiceIdentityText final {
public:
    /// @brief The most digits of one number; a longer one is refused even when the zeros in front of it leave a number.
    static constexpr std::size_t most_digits = 5;

    /// @brief Reads an identity.
    /// @param text Three numbers of one to `most_digits` decimal digits, separated by dots, each from 0 to 65535, with no sign and no space.
    /// @return The identity, or nothing for any other text.
    [[nodiscard]] static std::optional<domain::ServiceIdentity> from_text(std::string_view text) noexcept
    {
        std::uint16_t numbers[3]{};
        for (std::size_t at = 0; at < 3; ++at) {
            const auto dot = at < 2 ? text.find('.') : std::string_view::npos;
            if (at < 2 && dot == std::string_view::npos) { return std::nullopt; }
            const auto part = text.substr(0, dot);
            if (part.size() > most_digits) { return std::nullopt; }
            const auto number = DecimalText(part).as<std::uint16_t>();
            if (!number) { return std::nullopt; }
            numbers[at] = *number;
            if (at < 2) { text.remove_prefix(dot + 1); }
        }
        return domain::ServiceIdentity{numbers[0], numbers[1], domain::ServiceId(numbers[2])};
    }

    /// @brief Writes an identity in the form `from_text` reads back.
    /// @param identity The identity.
    /// @return The text, each number in decimal without leading zeros.
    [[nodiscard]] static std::string to_text(const domain::ServiceIdentity& identity)
    {
        return std::format("{}.{}.{}", identity.original_network, identity.transport_stream, identity.service.value());
    }
};

} // namespace qvn::application