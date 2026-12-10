#pragma once

#include <cstddef>
#include <expected>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "application/band_plan_error.hpp"
#include "application/carrier_plan.hpp"

namespace qvn::application {

/// @brief Names the band plans of a table and hands each out by name.
/// @details A table is text, one plan per line: `name kind first/width*channels ...`. The name is lowercase letters,
/// digits and hyphens; the kind selects the leaf that makes the plan; each block is the centre of its first channel,
/// the channel width and the channel count, in hertz. The `cable` kind also takes `symbols=a,b,...`, the symbol rates
/// to try on each channel, most likely first. Text from `#` to the end of a line is a comment.
class BandPlanRegistry final {
public:
    /// @brief The most bytes a table may hold.
    static constexpr std::size_t max_text_bytes = std::size_t{64} * 1024;
    /// @brief The most plans a table may hold.
    static constexpr std::size_t max_plans = 256;
    /// @brief The longest plan name.
    static constexpr std::size_t max_name_length = 32;

    /// @brief Reads a table.
    /// @param text The table.
    /// @return The registry, or the refusal with the line that caused it.
    [[nodiscard]] static std::expected<BandPlanRegistry, BandPlanFailure> parse(std::string_view text);

    /// @brief Reads the table compiled into the library.
    /// @return The registry.
    /// @exception std::logic_error The compiled table is invalid.
    [[nodiscard]] static BandPlanRegistry embedded();

    /// @brief Gets the kinds a table line may name.
    /// @return The kind names, with static storage.
    [[nodiscard]] static std::vector<std::string_view> kinds();

    /// @brief Gets the plan names in table order.
    /// @return The names, valid while the registry lives.
    [[nodiscard]] std::vector<std::string_view> names() const;

    /// @brief Gets a plan by name.
    /// @param name The name, compared exactly.
    /// @return The plan, which holds at least one carrier group since a table refuses a block of no channels, or
    /// `BandPlanError::unknown_plan`.
    [[nodiscard]] std::expected<std::shared_ptr<const CarrierPlan>, BandPlanError> make(std::string_view name) const;

private:
    struct Entry {
        std::string name;
        std::shared_ptr<const CarrierPlan> plan;
    };

    explicit BandPlanRegistry(std::vector<Entry> entries) noexcept : entries_(std::move(entries)) {}

    std::vector<Entry> entries_;
};

} // namespace qvn::application
