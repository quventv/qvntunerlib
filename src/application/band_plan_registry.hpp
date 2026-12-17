#pragma once

#include <chrono>
#include <cstddef>
#include <expected>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "application/band_plan_error.hpp"
#include "application/carrier_plan.hpp"
#include "application/multiplex_key.hpp"

namespace qvn::application {

/// @brief What a table says of a plan besides its carriers.
struct PlanDescription {
    /// @brief The longest title, in characters.
    static constexpr std::size_t longest_title = 64;
    /// @brief The most countries a plan names.
    static constexpr std::size_t most_countries = 64;

    /// @brief The English name a caller shows next to the name of the plan; the name itself when the line gives none.
    std::string title;
    /// @brief The ISO 3166-1 alpha-2 codes of the countries the plan covers, in capitals and alphabetical order; empty when the line names none.
    std::vector<std::string> countries;
};

/// @brief What a plan of a table holds, read without making a scan of it.
struct PlanSummary {
    /// @brief The name of the plan.
    std::string name;
    /// @brief What its line says of it.
    PlanDescription description;
    /// @brief The systems its carriers use, each once, in the order the first carrier that uses it comes.
    std::vector<MultiplexDelivery> deliveries;
    /// @brief The number of carrier groups, the frequencies a scan visits.
    std::size_t groups;
    /// @brief The number of candidates over all the groups, each a tuning a scan may try.
    std::size_t candidates;

    /// @brief Gives the longest a scan of the plan takes when nothing locks: every candidate waits the whole lock wait.
    /// @param lock_wait The longest wait for a tuner to lock.
    /// @return The time, rounded up to whole seconds.
    [[nodiscard]] std::chrono::seconds worst_case(std::chrono::milliseconds lock_wait) const noexcept
    {
        return std::chrono::ceil<std::chrono::seconds>(lock_wait * static_cast<std::chrono::milliseconds::rep>(candidates));
    }
};

/// @brief Names the band plans of a table and hands each out by name.
/// @details A table is text, one plan per line: `name kind first/width*channels ...`. The name is lowercase letters,
/// digits and hyphens; the kind selects the leaf that makes the plan; each block is the centre of its first channel,
/// the channel width and the channel count, in hertz. The `cable` kind also takes `symbols=a,b,...`, the symbol rates
/// to try on each channel, most likely first. Every kind also takes `title=`, the English name of the plan with its words joined by `_`, and
/// `countries=`, ISO 3166-1 alpha-2 codes separated by commas. Text from `#` to the end of a line is a comment.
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

    /// @brief Describes every plan, in table order.
    /// @return The summaries, made when the table was read.
    [[nodiscard]] std::vector<PlanSummary> summaries() const;

    /// @brief Gets a plan by name.
    /// @param name The name, compared exactly.
    /// @return The plan, which holds at least one carrier group since a table refuses a block of no channels, or
    /// `BandPlanError::unknown_plan`.
    [[nodiscard]] std::expected<std::shared_ptr<const CarrierPlan>, BandPlanError> make(std::string_view name) const;

private:
    /// @brief One plan of the table.
    struct Entry {
        /// @brief The name.
        std::string name;
        /// @brief The plan.
        std::shared_ptr<const CarrierPlan> plan;
        /// @brief What the line says of it.
        PlanDescription description;
    };

    /// @brief Takes the plans of a table and describes each once, since the table never changes.
    /// @param entries The plans, in table order.
    explicit BandPlanRegistry(std::vector<Entry> entries);

    std::vector<Entry> entries_;
    std::vector<PlanSummary> summaries_;
};

} // namespace qvn::application
