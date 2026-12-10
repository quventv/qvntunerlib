#include "application/band_plan_registry.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <span>
#include <stdexcept>

#include "application/band_plan_data.hpp"
#include "application/decimal_text.hpp"
#include "application/grid_band_plans.hpp"

namespace qvn::application {

namespace {

/// @brief Makes the plan of one kind from a checked grid.
class PlanKind {
public:
    virtual ~PlanKind() = default;

    /// @brief Gets the name a table line gives to select this kind.
    [[nodiscard]] virtual std::string_view name() const noexcept = 0;

    /// @brief Makes the plan.
    /// @param grid The channels of the plan.
    /// @return The plan.
    [[nodiscard]] virtual std::shared_ptr<const CarrierPlan> make(ChannelGrid grid) const = 0;
};

class TerrestrialKind final : public PlanKind {
public:
    [[nodiscard]] std::string_view name() const noexcept override { return "terrestrial"; }
    [[nodiscard]] std::shared_ptr<const CarrierPlan> make(ChannelGrid grid) const override
    {
        return std::make_shared<TerrestrialGridPlan>(std::move(grid));
    }
};

class AtscKind final : public PlanKind {
public:
    [[nodiscard]] std::string_view name() const noexcept override { return "atsc"; }
    [[nodiscard]] std::shared_ptr<const CarrierPlan> make(ChannelGrid grid) const override
    {
        return std::make_shared<AtscGridPlan>(std::move(grid));
    }
};

const TerrestrialKind terrestrial_kind;
const AtscKind atsc_kind;
const std::array<const PlanKind*, 2> plan_kinds{&terrestrial_kind, &atsc_kind};

BandPlanError from(DecimalError error) noexcept
{
    return error == DecimalError::range ? BandPlanError::range : BandPlanError::syntax;
}

bool is_name(std::string_view text) noexcept
{
    return !text.empty() && text.size() <= BandPlanRegistry::max_name_length && text.front() != '-' &&
           std::ranges::all_of(text, [](char each) { return (each >= 'a' && each <= 'z') || (each >= '0' && each <= '9') || each == '-'; });
}

/// @brief Splits a line into its blank-separated fields.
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
std::expected<ChannelBlock, BandPlanError> block_of(std::string_view field)
{
    const auto slash = field.find('/');
    const auto star = field.find('*');
    if (slash == std::string_view::npos || star == std::string_view::npos || star < slash) {
        return std::unexpected(BandPlanError::syntax);
    }
    const auto first = read_decimal<std::uint64_t>(field.substr(0, slash));
    const auto width = read_decimal<std::uint32_t>(field.substr(slash + 1, star - slash - 1));
    const auto channels = read_decimal<std::uint32_t>(field.substr(star + 1));
    if (!first) { return std::unexpected(from(first.error())); }
    if (!width) { return std::unexpected(from(width.error())); }
    if (!channels) { return std::unexpected(from(channels.error())); }
    return ChannelBlock{*first, *width, *channels};
}

/// @brief Reads one table line already split into fields.
std::expected<std::shared_ptr<const CarrierPlan>, BandPlanError> plan_of(std::span<const std::string_view> fields)
{
    const auto kind = std::ranges::find_if(plan_kinds, [&fields](const PlanKind* each) { return each->name() == fields[1]; });
    if (kind == plan_kinds.end()) { return std::unexpected(BandPlanError::unknown_kind); }
    std::vector<ChannelBlock> blocks;
    for (const auto field : fields.subspan(2)) {
        if (blocks.size() == ChannelGrid::max_blocks) { return std::unexpected(BandPlanError::range); }
        const auto block = block_of(field);
        if (!block) { return std::unexpected(block.error()); }
        blocks.push_back(*block);
    }
    auto grid = ChannelGrid::make(blocks);
    if (!grid) { return std::unexpected(grid.error()); }
    return (*kind)->make(std::move(*grid));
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
    auto parsed = parse(embedded_band_plan_text());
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
