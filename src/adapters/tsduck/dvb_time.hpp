#pragma once

#include <chrono>
#include <cstdint>
#include <optional>
#include <span>

namespace qvn::adapters {

/// @brief Reads the instants and lengths that DVB tables write as a modified Julian date and packed decimal digits.
class DvbTime final {
public:
    /// @brief Reads a time of day or a length.
    /// @param bytes At least three bytes of packed decimal hours, minutes and seconds.
    /// @param hours_limit The exclusive upper bound of the hours: 24 for a time of day, 100 for a length.
    /// @return The time since the start of the day, or nothing when a digit is not decimal or a field is out of range.
    [[nodiscard]] std::optional<std::chrono::seconds> time_of_day(std::span<const std::uint8_t> bytes, int hours_limit) const
    {
        const auto hours = packed(bytes[0], hours_limit);
        const auto minutes = packed(bytes[1], 60);
        const auto seconds = packed(bytes[2], 60);
        if (!hours || !minutes || !seconds) { return std::nullopt; }
        return std::chrono::hours(*hours) + std::chrono::minutes(*minutes) + std::chrono::seconds(*seconds);
    }

    /// @brief Reads an instant in universal time.
    /// @param bytes At least five bytes: the modified Julian date in two, then the time of day in three.
    /// @return The instant, or nothing when the time of day is not one.
    [[nodiscard]] std::optional<std::chrono::sys_seconds> instant(std::span<const std::uint8_t> bytes) const
    {
        const auto time = time_of_day(bytes.subspan(2), 24);
        if (!time) { return std::nullopt; }
        const int date = (bytes[0] << 8) | bytes[1];
        return std::chrono::sys_days(std::chrono::days(date - unix_epoch_date)) + *time;
    }

private:
    // The modified Julian date of 1970-01-01.
    static constexpr int unix_epoch_date = 40587;

    /// @brief Reads two packed decimal digits within a limit.
    /// @param byte The packed digits.
    /// @param limit The exclusive upper bound.
    /// @return The value, or nothing when a digit is not decimal or the value reaches the limit.
    [[nodiscard]] std::optional<int> packed(std::uint8_t byte, int limit) const
    {
        const int tens = byte >> 4;
        const int units = byte & 0x0F;
        const int value = tens * 10 + units;
        return tens > 9 || units > 9 || value >= limit ? std::nullopt : std::optional(value);
    }
};

} // namespace qvn::adapters
