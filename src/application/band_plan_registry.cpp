#include "application/band_plan_registry.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <stdexcept>

#include "application/decimal_text.hpp"
#include "application/table_text.hpp"
#include "application/grid_band_plans.hpp"
#include "application/plan_options.hpp"

namespace qvn::application {

namespace {

/// @brief The table compiled into the library: the plans a scan may ask when none is given.
constexpr std::string_view embedded_table = R"(europe terrestrial 177500000/7000000*8 474000000/8000000*28 title=Europe,_DVB-T_and_DVB-T2 countries=AD,AL,AT,BA,BE,BG,CH,CY,CZ,DE,DK,EE,ES,FI,FR,GR,HR,HU,IE,IS,IT,LI,LT,LU,LV,MC,ME,MK,MT,NL,NO,PL,PT,RO,RS,SE,SI,SK,SM
uk terrestrial 474000000/8000000*28 title=United_Kingdom,_DVB-T_and_DVB-T2 countries=GB
france terrestrial 474000000/8000000*28 title=France,_DVB-T_and_DVB-T2 countries=FR
usa atsc 57000000/6000000*3 79000000/6000000*2 177000000/6000000*7 473000000/6000000*23 title=United_States,_ATSC countries=US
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
    /// @param options The options of the line; the kind takes the ones it reads.
    /// @return The plan, or the reason the line does not suit the kind.
    [[nodiscard]] virtual std::expected<std::shared_ptr<const CarrierPlan>, BandPlanError> make(
        ChannelGrid grid, PlanOptions& options) const = 0;
};

/// @brief Makes DVB-T plans that fall back to DVB-T2.
class TerrestrialKind final : public PlanKind {
public:
    /// @inheritdoc
    [[nodiscard]] std::string_view name() const noexcept override { return "terrestrial"; }

    /// @inheritdoc
    [[nodiscard]] std::expected<std::shared_ptr<const CarrierPlan>, BandPlanError> make(ChannelGrid grid, PlanOptions&) const override
    {
        return std::make_shared<TerrestrialGridPlan>(std::move(grid));
    }
};

/// @brief Makes ATSC plans.
class AtscKind final : public PlanKind {
public:
    /// @inheritdoc
    [[nodiscard]] std::string_view name() const noexcept override { return "atsc"; }

    /// @inheritdoc
    [[nodiscard]] std::expected<std::shared_ptr<const CarrierPlan>, BandPlanError> make(ChannelGrid grid, PlanOptions&) const override
    {
        return std::make_shared<AtscGridPlan>(std::move(grid));
    }
};

/// @brief Maps a number refusal to the refusal of a table.
/// @param error The number refusal.
/// @return The table refusal.
BandPlanError from(DecimalError error) noexcept
{
    return error == DecimalError::range ? BandPlanError::range : BandPlanError::syntax;
}

/// @brief Makes DVB-C plans, which need the symbol rates to try.
class CableKind final : public PlanKind {
public:
    /// @inheritdoc
    [[nodiscard]] std::string_view name() const noexcept override { return "cable"; }

    /// @inheritdoc
    [[nodiscard]] std::expected<std::shared_ptr<const CarrierPlan>, BandPlanError> make(ChannelGrid grid, PlanOptions& options) const override
    {
        const auto list = options.take("symbols");
        if (!list) { return std::unexpected(BandPlanError::syntax); }
        auto rates = symbol_rates_of(*list);
        if (!rates) { return std::unexpected(rates.error()); }
        auto plan = CableGridPlan::make(std::move(grid), std::move(*rates));
        if (!plan) { return std::unexpected(plan.error()); }
        return std::make_shared<CableGridPlan>(std::move(*plan));
    }

private:
    /// @brief Reads the list of a `symbols` option.
    /// @param list The rates in symbols per second, separated by commas.
    /// @return The rates, or the reason the list was refused.
    [[nodiscard]] static std::expected<std::vector<std::uint32_t>, BandPlanError> symbol_rates_of(std::string_view list)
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
};

/// @brief The kinds a table line may name.
const TerrestrialKind terrestrial_kind;
const AtscKind atsc_kind;
const CableKind cable_kind;
/// @brief The kinds in the order the registry lists them.
const std::array<const PlanKind*, 3> plan_kinds{&terrestrial_kind, &atsc_kind, &cable_kind};

/// @brief Determines whether a text is a valid plan name.
/// @param text The text.
/// @return `true` for 1 to 32 lowercase letters, digits or hyphens, not starting with a hyphen.
bool is_name(std::string_view text) noexcept
{
    return !text.empty() && text.size() <= BandPlanRegistry::max_name_length && text.front() != '-' &&
           std::ranges::all_of(text, [](char each) { return (each >= 'a' && each <= 'z') || (each >= '0' && each <= '9') || each == '-'; });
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

/// @brief Reads the `title` and `countries` options every kind takes.
/// @param name The name of the plan, which is the title when the line gives none.
/// @param options The options of the line; the two are marked read.
/// @return The description, or `BandPlanError::syntax` for a title that is empty, too long or not plain text, and for a code that is not two capital letters or repeats.
std::expected<PlanDescription, BandPlanError> description_of(std::string_view name, PlanOptions& options)
{
    PlanDescription description{std::string(name), {}};
    if (const auto title = options.take("title")) {
        description.title.assign(*title);
        std::ranges::replace(description.title, '_', ' ');
        const auto plain = [](char each) { return each >= ' ' && each <= '~'; };
        if (description.title.size() > PlanDescription::longest_title || !std::ranges::all_of(description.title, plain)) { return std::unexpected(BandPlanError::syntax); }
    }
    if (auto countries = options.take("countries")) {
        // A trailing comma leaves an empty code, which is refused.
        for (bool more = true; more;) {
            const auto end = std::min(countries->find(','), countries->size());
            const auto code = countries->substr(0, end);
            const bool valid = code.size() == 2 && std::ranges::all_of(code, [](char each) { return each >= 'A' && each <= 'Z'; });
            if (!valid || description.countries.size() == PlanDescription::most_countries) { return std::unexpected(BandPlanError::syntax); }
            description.countries.emplace_back(code);
            more = end < countries->size();
            countries->remove_prefix(std::min(end + 1, countries->size()));
        }
        std::ranges::sort(description.countries);
        if (std::ranges::adjacent_find(description.countries) != description.countries.end()) { return std::unexpected(BandPlanError::syntax); }
    }
    return description;
}

/// @brief What a table line makes: the plan and what the line says of it.
struct ParsedPlan {
    /// @brief The plan.
    std::shared_ptr<const CarrierPlan> plan;
    /// @brief What the line says of it.
    PlanDescription description;
};

/// @brief Makes the plan a table line describes.
/// @param fields The fields of the line: name, kind, then blocks and `key=text` options.
/// @return The plan with its description, or the reason the line was refused.
std::expected<ParsedPlan, BandPlanError> plan_of(std::span<const std::string_view> fields)
{
    const auto kind = std::ranges::find_if(plan_kinds, [&fields](const PlanKind* each) { return each->name() == fields[1]; });
    if (kind == plan_kinds.end()) { return std::unexpected(BandPlanError::unknown_kind); }
    std::vector<ChannelBlock> blocks;
    std::vector<std::string_view> option_fields;
    for (const auto field : fields.subspan(2)) {
        if (field.contains('=')) {
            option_fields.push_back(field);
            continue;
        }
        if (blocks.size() == ChannelGrid::max_blocks) { return std::unexpected(BandPlanError::range); }
        const auto block = block_of(field);
        if (!block) { return std::unexpected(block.error()); }
        blocks.push_back(*block);
    }
    auto options = PlanOptions::parse(option_fields);
    if (!options) { return std::unexpected(options.error()); }
    auto grid = ChannelGrid::make(blocks);
    if (!grid) { return std::unexpected(grid.error()); }
    auto description = description_of(fields[0], *options);
    if (!description) { return std::unexpected(description.error()); }
    auto plan = (*kind)->make(std::move(*grid), *options);
    if (!plan) { return std::unexpected(plan.error()); }
    if (!options->unread().empty()) { return std::unexpected(BandPlanError::syntax); }
    return ParsedPlan{std::move(*plan), std::move(*description)};
}

} // namespace

std::expected<BandPlanRegistry, BandPlanFailure> BandPlanRegistry::parse(std::string_view text)
{
    if (text.size() > max_text_bytes) { return std::unexpected(BandPlanFailure{BandPlanError::too_large}); }
    std::vector<Entry> entries;
    TableText lines(text);
    while (const auto line = lines.next()) {
        const auto& fields = line->fields;
        const auto refuse = [number = line->number](BandPlanError error) { return std::unexpected(BandPlanFailure{error, number}); };
        if (fields.size() < 3 || !is_name(fields[0])) { return refuse(BandPlanError::syntax); }
        if (std::ranges::any_of(entries, [&fields](const Entry& each) { return each.name == fields[0]; })) {
            return refuse(BandPlanError::duplicate_name);
        }
        if (entries.size() == max_plans) { return refuse(BandPlanError::too_large); }
        auto plan = plan_of(fields);
        if (!plan) { return refuse(plan.error()); }
        entries.push_back({std::string(fields[0]), std::move(plan->plan), std::move(plan->description)});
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
    names.reserve(plan_kinds.size());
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

std::vector<PlanSummary> BandPlanRegistry::summaries() const { return summaries_; }

BandPlanRegistry::BandPlanRegistry(std::vector<Entry> entries) : entries_(std::move(entries))
{
    std::vector<PlanSummary>& summaries = summaries_;
    summaries.reserve(entries_.size());
    for (const auto& entry : entries_) {
        PlanSummary summary{entry.name, entry.description, {}, 0, 0};
        for (const auto& group : entry.plan->groups()) {
            ++summary.groups;
            for (const auto& candidate : group.candidates()) {
                ++summary.candidates;
                const auto delivery = MultiplexKeyReader().read(*candidate).delivery;
                if (std::ranges::find(summary.deliveries, delivery) == summary.deliveries.end()) { summary.deliveries.push_back(delivery); }
            }
        }
        summaries.push_back(std::move(summary));
    }
}

std::expected<std::shared_ptr<const CarrierPlan>, BandPlanError> BandPlanRegistry::make(std::string_view name) const
{
    const auto found = std::ranges::find(entries_, name, &Entry::name);
    if (found == entries_.end()) { return std::unexpected(BandPlanError::unknown_plan); }
    return found->plan;
}

} // namespace qvn::application
