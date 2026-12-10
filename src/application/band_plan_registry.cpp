#include "application/band_plan_registry.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <stdexcept>

#include "application/decimal_text.hpp"
#include "application/grid_band_plans.hpp"

namespace qvn::application {

namespace {

constexpr std::string_view embedded_table = R"(europe terrestrial 177500000/7000000*8 474000000/8000000*28
uk terrestrial 474000000/8000000*28
france terrestrial 474000000/8000000*28
usa atsc 57000000/6000000*3 79000000/6000000*2 177000000/6000000*7 473000000/6000000*23
)";

/// @brief Makes the plan of one kind from a checked grid.
class PlanKind {
public:
    virtual ~PlanKind() = default;

    /// @brief Gets the name a table line gives to select this kind.
    /// @return The name.
    [[nodiscard]] virtual std::string_view name() const noexcept = 0;

    /// @brief Makes the plan.
    /// @param grid The channels of the plan.
    /// @param symbol_rates The `symbols=` option of the line, when it has one.
    /// @return The plan, or the reason the line does not suit the kind.
    [[nodiscard]] virtual std::expected<std::shared_ptr<const CarrierPlan>, BandPlanError> make(
        ChannelGrid grid, const std::optional<std::vector<std::uint32_t>>& symbol_rates) const = 0;
};

/// @brief Makes DVB-T plans that fall back to DVB-T2.
class TerrestrialKind final : public PlanKind {
public:
    /// @inheritdoc
    [[nodiscard]] std::string_view name() const noexcept override { return "terrestrial"; }

    /// @inheritdoc
    [[nodiscard]] std::expected<std::shared_ptr<const CarrierPlan>, BandPlanError> make(
        ChannelGrid grid, const std::optional<std::vector<std::uint32_t>>& symbol_rates) const override
    {
        if (symbol_rates) { return std::unexpected(BandPlanError::syntax); }
        return std::make_shared<TerrestrialGridPlan>(std::move(grid));
    }
};

/// @brief Makes ATSC plans.
class AtscKind final : public PlanKind {
public:
    /// @inheritdoc
    [[nodiscard]] std::string_view name() const noexcept override { return "atsc"; }

    /// @inheritdoc
    [[nodiscard]] std::expected<std::shared_ptr<const CarrierPlan>, BandPlanError> make(
        ChannelGrid grid, const std::optional<std::vector<std::uint32_t>>& symbol_rates) const override
    {
        if (symbol_rates) { return std::unexpected(BandPlanError::syntax); }
        return std::make_shared<AtscGridPlan>(std::move(grid));
    }
};

/// @brief Makes DVB-C plans, which need the symbol rates to try.
class CableKind final : public PlanKind {
public:
    /// @inheritdoc
    [[nodiscard]] std::string_view name() const noexcept override { return "cable"; }

    /// @inheritdoc
    [[nodiscard]] std::expected<std::shared_ptr<const CarrierPlan>, BandPlanError> make(
        ChannelGrid grid, const std::optional<std::vector<std::uint32_t>>& symbol_rates) const override
    {
        if (!symbol_rates) { return std::unexpected(BandPlanError::syntax); }
        auto plan = CableGridPlan::make(std::move(grid), *symbol_rates);
        if (!plan) { return std::unexpected(plan.error()); }
        return std::make_shared<CableGridPlan>(std::move(*plan));
    }
};

const TerrestrialKind terrestrial_kind;
const AtscKind atsc_kind;
const CableKind cable_kind;
const std::array<const PlanKind*, 3> plan_kinds{&terrestrial_kind, &atsc_kind, &cable_kind};

/// @brief Maps a number refusal to the refusal of a table.
/// @param error The number refusal.
/// @return The table refusal.
BandPlanError from(DecimalError error) noexcept
{
    return error == DecimalError::range ? BandPlanError::range : BandPlanError::syntax;
}

/// @brief Determines whether a text is a valid plan name.
/// @param text The text.
/// @return `true` for 1 to 32 lowercase letters, digits or hyphens, not starting with a hyphen.
bool is_name(std::string_view text) noexcept
{
    return !text.empty() && text.size() <= BandPlanRegistry::max_name_length && text.front() != '-' &&
           std::ranges::all_of(text, [](char each) { return (each >= 'a' && each <= 'z') || (each >= '0' && each <= '9') || each == '-'; });
}

/// @brief Splits a line into its blank-separated fields.
/// @param line The line, without comment.
/// @return The fields, viewing the line.
std::vector<std::string_view> fields_of(std::string_view line)
{
    std::vector<std::string_view> fields;
    constexpr std::string_view blanks = " \t\r";
    for (;;) {
        line.remove_prefix(std::min(line.find_first_not_of(blanks), line.size()));
        if (line.empty()) { return fields; }
        const auto end = std::min(line.find_first_of(blanks), line.size());
        fields.push_back(line.substr(0, end));
        line.remove_prefix(end);
    }
}

/// @brief Reads one `first/width*channels` field.
/// @param field The field.
/// @return The block, or the reason the field was refused.
std::expected<ChannelBlock, BandPlanError> block_of(std::string_view field)
{
    const auto slash = field.find('/');
    const auto star = field.find('*');
    if (slash == std::string_view::npos || star == std::string_view::npos || star < slash) {
        return std::unexpected(BandPlanError::syntax);
    }
    const auto first = DecimalText(field.substr(0, slash)).as<std::uint64_t>();
    const auto width = DecimalText(field.substr(slash + 1, star - slash - 1)).as<std::uint32_t>();
    const auto channels = DecimalText(field.substr(star + 1)).as<std::uint32_t>();
    if (!first) { return std::unexpected(from(first.error())); }
    if (!width) { return std::unexpected(from(width.error())); }
    if (!channels) { return std::unexpected(from(channels.error())); }
    return ChannelBlock{*first, *width, *channels};
}

/// @brief Reads the list of a `symbols=` option.
/// @param list The rates in symbols per second, separated by commas.
/// @return The rates, or the reason the list was refused.
std::expected<std::vector<std::uint32_t>, BandPlanError> symbol_rates_of(std::string_view list)
{
    std::vector<std::uint32_t> rates;
    for (;;) {
        if (rates.size() == CableGridPlan::max_symbol_rates) { return std::unexpected(BandPlanError::range); }
        const auto end = std::min(list.find(','), list.size());
        const auto rate = DecimalText(list.substr(0, end)).as<std::uint32_t>();
        if (!rate) { return std::unexpected(from(rate.error())); }
        rates.push_back(*rate);
        if (end == list.size()) { return rates; }
        list.remove_prefix(end + 1);
    }
}

/// @brief Makes the plan a table line describes.
/// @param fields The fields of the line: name, kind, then blocks and options.
/// @return The plan, or the reason the line was refused.
std::expected<std::shared_ptr<const CarrierPlan>, BandPlanError> plan_of(std::span<const std::string_view> fields)
{
    constexpr std::string_view symbols_option = "symbols=";
    const auto kind = std::ranges::find_if(plan_kinds, [&fields](const PlanKind* each) { return each->name() == fields[1]; });
    if (kind == plan_kinds.end()) { return std::unexpected(BandPlanError::unknown_kind); }
    std::vector<ChannelBlock> blocks;
    std::optional<std::vector<std::uint32_t>> symbol_rates;
    for (const auto field : fields.subspan(2)) {
        if (field.contains('=')) {
            if (!field.starts_with(symbols_option) || symbol_rates) { return std::unexpected(BandPlanError::syntax); }
            auto rates = symbol_rates_of(field.substr(symbols_option.size()));
            if (!rates) { return std::unexpected(rates.error()); }
            symbol_rates = std::move(*rates);
            continue;
        }
        if (blocks.size() == ChannelGrid::max_blocks) { return std::unexpected(BandPlanError::range); }
        const auto block = block_of(field);
        if (!block) { return std::unexpected(block.error()); }
        blocks.push_back(*block);
    }
    auto grid = ChannelGrid::make(blocks);
    if (!grid) { return std::unexpected(grid.error()); }
    return (*kind)->make(std::move(*grid), symbol_rates);
}

} // namespace

std::expected<BandPlanRegistry, BandPlanFailure> BandPlanRegistry::parse(std::string_view text)
{
    if (text.size() > max_text_bytes) { return std::unexpected(BandPlanFailure{BandPlanError::too_large}); }
    std::vector<Entry> entries;
    for (std::size_t line_number = 1; !text.empty(); ++line_number) {
        const auto end = std::min(text.find('\n'), text.size());
        const auto line = text.substr(0, end);
        text.remove_prefix(std::min(end + 1, text.size()));
        const auto fields = fields_of(line.substr(0, line.find('#')));
        if (fields.empty()) { continue; }
        const auto refuse = [line_number](BandPlanError error) { return std::unexpected(BandPlanFailure{error, line_number}); };
        if (fields.size() < 3 || !is_name(fields[0])) { return refuse(BandPlanError::syntax); }
        if (std::ranges::any_of(entries, [&fields](const Entry& each) { return each.name == fields[0]; })) {
            return refuse(BandPlanError::duplicate_name);
        }
        if (entries.size() == max_plans) { return refuse(BandPlanError::too_large); }
        auto plan = plan_of(fields);
        if (!plan) { return refuse(plan.error()); }
        entries.push_back({std::string(fields[0]), std::move(*plan)});
    }
    if (entries.empty()) { return std::unexpected(BandPlanFailure{BandPlanError::empty}); }
    return BandPlanRegistry(std::move(entries));
}

BandPlanRegistry BandPlanRegistry::embedded()
{
    auto parsed = parse(embedded_table);
    if (!parsed) { throw std::logic_error("The compiled band plan table is invalid"); }
    return std::move(*parsed);
}

std::vector<std::string_view> BandPlanRegistry::kinds()
{
    std::vector<std::string_view> names;
    for (const auto* kind : plan_kinds) { names.push_back(kind->name()); }
    return names;
}

std::vector<std::string_view> BandPlanRegistry::names() const
{
    std::vector<std::string_view> names;
    names.reserve(entries_.size());
    for (const auto& entry : entries_) { names.push_back(entry.name); }
    return names;
}

std::expected<std::shared_ptr<const CarrierPlan>, BandPlanError> BandPlanRegistry::make(std::string_view name) const
{
    const auto found = std::ranges::find(entries_, name, &Entry::name);
    if (found == entries_.end()) { return std::unexpected(BandPlanError::unknown_plan); }
    return found->plan;
}

} // namespace qvn::application
