#pragma once

#include <cstddef>
#include <expected>
#include <optional>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

#include "application/band_plan_error.hpp"

namespace qvn::application {

/// @brief Holds the `key=text` options of one plan line and tracks which a kind has read.
class PlanOptions final {
public:
    /// @brief The most options a line carries.
    static constexpr std::size_t max_options = 8;
    /// @brief The longest option text, in bytes.
    static constexpr std::size_t max_text_length = 256;

    /// @brief Reads the option fields of a line.
    /// @param fields Fields of the form `key=text`; they must outlive the options.
    /// @return The options, `BandPlanError::syntax` for a field without a key, without text or with a repeated key, or
    /// `BandPlanError::range` for more than `max_options` fields or a text over `max_text_length`.
    /// @details A key is one or more lowercase letters.
    [[nodiscard]] static std::expected<PlanOptions, BandPlanError> parse(std::span<const std::string_view> fields);

    /// @brief Gets the text of an option and marks it read.
    /// @param key The key.
    /// @return The text, or nothing when the line has no such option.
    [[nodiscard]] std::optional<std::string_view> take(std::string_view key) noexcept;

    /// @brief Gets the keys no kind has read.
    /// @return The keys, in line order.
    [[nodiscard]] std::vector<std::string_view> unread() const;

private:
    /// @brief One option of the line.
    struct Option {
        /// @brief The key.
        std::string_view key;
        /// @brief The text.
        std::string_view text;
        /// @brief Whether a kind has taken it.
        bool read;
    };

    /// @brief Holds options already checked.
    /// @param options The options, in line order.
    explicit PlanOptions(std::vector<Option> options) noexcept : options_(std::move(options)) {}

    std::vector<Option> options_;
};

} // namespace qvn::application
