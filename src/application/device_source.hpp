#pragma once

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <optional>
#include <span>
#include <string_view>
#include <system_error>

#include "application/device_inventory.hpp"

namespace qvn::application {

/// @brief Finds the listed device a source names.
/// @details A source is a position written as `:<n>`, or the name of a device as the inventory writes it, compared without regard to
/// the case of ASCII letters. The empty source names the first device. Devices of one name, as the twins of one model are, are told
/// apart by their position; the name takes the first.
class DeviceSource final {
public:
    /// @brief Finds the position a source names in a listing.
    /// @param listed The listed devices.
    /// @param source The source.
    /// @return The position, or nothing when the source names none.
    [[nodiscard]] static std::optional<std::size_t> position_in(std::span<const TunerDevice> listed, std::string_view source)
    {
        if (source.empty()) { return listed.empty() ? std::nullopt : std::optional<std::size_t>(0); }
        if (source.size() > 1 && source.front() == ':') {
            const auto digits = source.substr(1);
            std::size_t position = 0;
            const auto [end, error] = std::from_chars(digits.data(), digits.data() + digits.size(), position);
            if (error != std::errc{} || end != digits.data() + digits.size() || position >= listed.size()) { return std::nullopt; }
            return position;
        }
        const auto found = std::ranges::find_if(listed, [source](const TunerDevice& each) { return same_text(each.name, source); });
        if (found == listed.end()) { return std::nullopt; }
        return static_cast<std::size_t>(found - listed.begin());
    }

private:
    /// @brief Folds the ASCII letters to lowercase and leaves every other byte.
    /// @param each The character.
    /// @return The character folded.
    [[nodiscard]] static constexpr char folded(char each) noexcept { return each >= 'A' && each <= 'Z' ? static_cast<char>(each - 'A' + 'a') : each; }

    /// @brief Compares two texts without regard to the case of ASCII letters.
    /// @param left The first text.
    /// @param right The second text.
    /// @return True when both hold the same characters once folded.
    [[nodiscard]] static bool same_text(std::string_view left, std::string_view right) noexcept
    {
        return std::ranges::equal(left, right, [](char a, char b) { return folded(a) == folded(b); });
    }
};

} // namespace qvn::application
