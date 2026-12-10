#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace qvn::adapters {

/// @brief Reads the instants and lengths that DVB tables write as a modified Julian date and packed decimal digits.
/// @details The bytes come from the stream, so a span that is too short is a refusal like a digit that is not decimal, and
/// not a violated precondition.
class DvbTime final {
public:
    /// @brief The bytes of a time of day or of a length: three packed decimal fields.
    static constexpr std::size_t clock_size = 3;

    /// @brief The bytes of an instant: the date in two, then the time of day.
    static constexpr std::size_t instant_size = 2 + clock_size;

    /// @brief Reads a time of day.
    /// @param bytes Packed decimal hours, minutes and seconds.
    /// @return The time since the start of the day, or nothing when fewer than three bytes were given, a digit is not
    /// decimal or a field is out of range (the hours reach twenty-four).
    [[nodiscard]] std::optional<std::chrono::seconds> time_of_day(std::span<const std::uint8_t> bytes) const { return read(bytes, hours_in_a_day); }

    /// @brief Reads a length, which may run to ninety-nine hours.
    /// @param bytes Packed decimal hours, minutes and seconds.
    /// @return The length, or nothing when fewer than three bytes were given, a digit is not decimal or a field is out of range.
    [[nodiscard]] std::optional<std::chrono::seconds> length(std::span<const std::uint8_t> bytes) const { return read(bytes, hours_in_a_length); }

    /// @brief Reads an instant in universal time.
    /// @param bytes The modified Julian date in two bytes, then the time of day in three.
    /// @return The instant, or nothing when fewer than five bytes were given or the time of day is not one.
    [[nodiscard]] std::optional<std::chrono::sys_seconds> instant(std::span<const std::uint8_t> bytes) const
    {
        if (bytes.size() < instant_size) { return std::nullopt; }
        const auto time = time_of_day(bytes.subspan(2));
        if (!time) { return std::nullopt; }
        const int date = (bytes[0] << 8) | bytes[1];
        return std::chrono::sys_days(std::chrono::days(date - unix_epoch_date)) + *time;
    }

private:
    // The modified Julian date of 1970-01-01.
    static constexpr int unix_epoch_date = 40587;
    // The exclusive bounds of the hours of a time of day and of a length.
    static constexpr int hours_in_a_day = 24;
    static constexpr int hours_in_a_length = 100;

    /// @brief Reads three packed decimal fields.
    /// @param bytes The bytes.
    /// @param hours_limit The exclusive upper bound of the hours.
    /// @return The time, or nothing when too few bytes were given or a field is refused.
    [[nodiscard]] std::optional<std::chrono::seconds> read(std::span<const std::uint8_t> bytes, int hours_limit) const
    {
        if (bytes.size() < clock_size) { return std::nullopt; }
        const auto hours = packed(bytes[0], hours_limit);
        const auto minutes = packed(bytes[1], 60);
        const auto seconds = packed(bytes[2], 60);
        if (!hours || !minutes || !seconds) { return std::nullopt; }
        return std::chrono::hours(*hours) + std::chrono::minutes(*minutes) + std::chrono::seconds(*seconds);
    }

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