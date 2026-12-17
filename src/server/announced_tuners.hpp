#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>

namespace qvntuner {

/// @brief The number of tuners a discovery answer can name, which is one byte: from 1 to 255.
/// @details The value is made once, where the number of tuners of a backend is first known, and travels to the place that
/// writes the answer, so no narrowing is done on the way.
class AnnouncedTuners final {
public:
    /// @brief Makes the count of a backend.
    /// @param tuners The number of tuners the backend has.
    /// @return The count, or nothing for none or for more than 255.
    [[nodiscard]] static std::optional<AnnouncedTuners> of(std::size_t tuners) noexcept
    {
        if (tuners == 0 || tuners > most) { return std::nullopt; }
        return AnnouncedTuners(static_cast<std::uint8_t>(tuners));
    }

    /// @brief Gets the count.
    /// @return A number from 1 to 255.
    [[nodiscard]] std::uint8_t count() const noexcept { return count_; }

private:
    /// @brief The most tuners a discovery answer names.
    static constexpr std::size_t most = 255;

    /// @brief Holds a count already checked.
    /// @param count The count, from 1 to 255.
    explicit AnnouncedTuners(std::uint8_t count) noexcept : count_(count) {}

    /// @brief The count.
    std::uint8_t count_;
};

} // namespace qvntuner
