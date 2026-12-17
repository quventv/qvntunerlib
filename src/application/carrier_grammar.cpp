#include "application/carrier_grammar.hpp"

#include <algorithm>
#include <array>
#include <concepts>
#include <cstdint>
#include <format>
#include <utility>

#include "application/decimal_text.hpp"
#include "application/multiplex_key.hpp"

namespace qvn::application {

namespace {

/// @brief Reads a whole decimal number.
/// @tparam Integer The type of the result.
/// @param text The text.
/// @return The number, or `range` when it does not fit and `syntax` for any other text.
template <std::integral Integer>
std::expected<Integer, CarrierError> integer(std::string_view text)
{
    const auto parsed = DecimalText(text).as<Integer>();
    if (!parsed) {
        return std::unexpected(parsed.error() == DecimalError::range ? CarrierError::range : CarrierError::syntax);
    }
    return *parsed;
}

/// @brief Reads a carrier frequency in hertz.
/// @param text The text.
/// @return The frequency, or `range` for one outside what a carrier takes.
std::expected<domain::Frequency, CarrierError> frequency(std::string_view text)
{
    const auto hertz = integer<std::uint64_t>(text);
    if (!hertz) { return std::unexpected(hertz.error()); }
    const auto found = domain::Frequency::from_hertz(*hertz);
    if (!found) { return std::unexpected(CarrierError::range); }
    return *found;
}

/// @brief Reads a symbol rate in symbols per second.
/// @param text The text.
/// @return The rate, or `range` for zero.
std::expected<std::uint32_t, CarrierError> symbol_rate(std::string_view text)
{
    const auto rate = integer<std::uint32_t>(text);
    if (!rate) { return std::unexpected(rate.error()); }
    if (*rate == 0) { return std::unexpected(CarrierError::range); }
    return *rate;
}

/// @brief Reads a polarisation letter, in either case.
/// @param text The text.
/// @return The polarisation, or `syntax` for any other text.
std::expected<domain::Polarisation, CarrierError> polarisation(std::string_view text)
{
    constexpr std::array choices{
        std::pair{"h", domain::Polarisation::horizontal}, std::pair{"H", domain::Polarisation::horizontal},
        std::pair{"v", domain::Polarisation::vertical}, std::pair{"V", domain::Polarisation::vertical},
        std::pair{"l", domain::Polarisation::left}, std::pair{"L", domain::Polarisation::left},
        std::pair{"r", domain::Polarisation::right}, std::pair{"R", domain::Polarisation::right},
    };
    const auto found = std::ranges::find(choices, text, &decltype(choices)::value_type::first);
    if (found == choices.end()) { return std::unexpected(CarrierError::syntax); }
    return found->second;
}

/// @brief Parses a named delivery system's fields.
class CarrierParser {
public:
    virtual ~CarrierParser() = default;
    /// @brief Parses a carrier.
    /// @param carrier The validated carrier frequency.
    /// @param fields The nonempty fields including kind and frequency.
    /// @return The multiplex or its grammar error.
    [[nodiscard]] virtual std::expected<std::shared_ptr<const domain::Multiplex>, CarrierError> parse(
        domain::Frequency carrier, std::span<const std::string_view> fields) const = 0;
};

/// @brief The channel width a terrestrial carrier takes when the text names none.
constexpr std::uint32_t default_bandwidth_hertz = 8'000'000;
/// @brief The most bytes of a carrier text.
constexpr std::size_t longest_text = 128;
/// @brief The most fields of a carrier text: the kind, the frequency and up to three more.
constexpr std::size_t most_fields = 5;

/// @brief Tells whether a terrestrial width exists in a generation.
/// @param hertz The width.
/// @param second Whether the generation is the second.
/// @return True when the generation has the width.
bool bandwidth_supported(std::uint32_t hertz, bool second)
{
    constexpr std::array first_generation{5'000'000u, 6'000'000u, 7'000'000u, 8'000'000u};
    constexpr std::array second_only{1'712'000u, 10'000'000u};
    return std::ranges::contains(first_generation, hertz) || (second && std::ranges::contains(second_only, hertz));
}

/// @brief Parses terrestrial carriers of one generation.
class TerrestrialParser final : public CarrierParser {
public:
    /// @brief Sets the delivery generation.
    /// @param generation The terrestrial generation.
    explicit TerrestrialParser(domain::TerrestrialGeneration generation) : generation_(generation) {}
    /// @inheritdoc
    [[nodiscard]] std::expected<std::shared_ptr<const domain::Multiplex>, CarrierError> parse(
        domain::Frequency carrier, std::span<const std::string_view> fields) const override
    {
        if (fields.size() > 4) { return std::unexpected(CarrierError::syntax); }
        std::uint32_t bandwidth = default_bandwidth_hertz;
        if (fields.size() >= 3) {
            const auto parsed = integer<std::uint32_t>(fields[2]);
            if (!parsed) { return std::unexpected(parsed.error()); }
            bandwidth = *parsed;
        }
        std::optional<domain::Plp> pipe;
        if (fields.size() == 4) {
            const auto parsed = integer<int>(fields[3]);
            if (!parsed) { return std::unexpected(parsed.error()); }
            const auto selected = domain::Plp::from(*parsed);
            if (!selected) { return std::unexpected(CarrierError::range); }
            pipe = *selected;
        }
        // A pipe means the second generation.
        if (!bandwidth_supported(bandwidth, generation_ == domain::TerrestrialGeneration::second || pipe.has_value())) {
            return std::unexpected(CarrierError::range);
        }
        return std::shared_ptr<const domain::Multiplex>(std::make_shared<domain::TerrestrialMultiplex>(carrier, bandwidth, pipe, generation_));
    }
private:
    domain::TerrestrialGeneration generation_;
};

/// @brief Parses cable carriers.
class CableParser final : public CarrierParser {
public:
    /// @inheritdoc
    [[nodiscard]] std::expected<std::shared_ptr<const domain::Multiplex>, CarrierError> parse(
        domain::Frequency carrier, std::span<const std::string_view> fields) const override
    {
        if (fields.size() != 3) { return std::unexpected(CarrierError::syntax); }
        const auto symbols = symbol_rate(fields[2]);
        if (!symbols) { return std::unexpected(symbols.error()); }
        return std::shared_ptr<const domain::Multiplex>(std::make_shared<domain::CableMultiplex>(carrier, *symbols));
    }
};

/// @brief Parses satellite carriers.
class SatelliteParser final : public CarrierParser {
public:
    /// @inheritdoc
    [[nodiscard]] std::expected<std::shared_ptr<const domain::Multiplex>, CarrierError> parse(
        domain::Frequency carrier, std::span<const std::string_view> fields) const override
    {
        if (fields.size() != 4 && (fields.size() != 5 || fields[4] != "2")) { return std::unexpected(CarrierError::syntax); }
        const auto pol = polarisation(fields[2]);
        if (!pol) { return std::unexpected(pol.error()); }
        const auto symbols = symbol_rate(fields[3]);
        if (!symbols) { return std::unexpected(symbols.error()); }
        return std::shared_ptr<const domain::Multiplex>(std::make_shared<domain::SatelliteMultiplex>(carrier, *pol, *symbols,
            fields.size() == 5 ? domain::SatelliteGeneration::second : domain::SatelliteGeneration::first));
    }
};

/// @brief Parses ATSC carriers.
class AtscParser final : public CarrierParser {
public:
    /// @inheritdoc
    [[nodiscard]] std::expected<std::shared_ptr<const domain::Multiplex>, CarrierError> parse(
        domain::Frequency carrier, std::span<const std::string_view> fields) const override
    {
        if (fields.size() != 2) { return std::unexpected(CarrierError::syntax); }
        return std::shared_ptr<const domain::Multiplex>(std::make_shared<domain::AtscMultiplex>(carrier));
    }
};

/// @brief Writes each multiplex leaf in the full spelling of the grammar.
class CarrierText final : public domain::MultiplexVisitor<std::string> {
public:
    /// @inheritdoc
    std::string visit(const domain::TerrestrialMultiplex& mux) override
    {
        const bool second = mux.generation() == domain::TerrestrialGeneration::second;
        auto text = std::format("{}:{}:{}", second ? "t2" : "t", mux.frequency().hertz(), mux.bandwidth_hertz());
        if (mux.plp()) { text += std::format(":{}", static_cast<unsigned>(mux.plp()->value())); }
        return text;
    }

    /// @inheritdoc
    std::string visit(const domain::CableMultiplex& mux) override { return std::format("c:{}:{}", mux.frequency().hertz(), mux.symbol_rate()); }

    /// @inheritdoc
    std::string visit(const domain::SatelliteMultiplex& mux) override
    {
        return std::format("s:{}:{}:{}{}", mux.frequency().hertz(), letter_of(mux.polarisation()), mux.symbol_rate(),
            mux.generation() == domain::SatelliteGeneration::second ? ":2" : "");
    }

    /// @inheritdoc
    std::string visit(const domain::AtscMultiplex& mux) override { return std::format("a:{}", mux.frequency().hertz()); }

private:
    /// @brief Gets the letter the grammar writes for a polarisation.
    [[nodiscard]] static char letter_of(domain::Polarisation polarisation) noexcept
    {
        switch (polarisation) {
        case domain::Polarisation::horizontal: return 'h';
        case domain::Polarisation::vertical: return 'v';
        case domain::Polarisation::left: return 'l';
        case domain::Polarisation::right: return 'r';
        }
        std::unreachable();
    }
};

} // namespace

std::string CarrierGrammar::text() const
{
    CarrierText writer;
    return multiplex_->accept(writer);
}

std::expected<CarrierGrammar, CarrierError> CarrierGrammar::parse(std::string_view text)
{
    if (text.empty() || text.size() > longest_text) {
        return std::unexpected(CarrierError::syntax);
    }
    if (text.find(':') == std::string_view::npos) {
        const auto carrier = frequency(text);
        if (!carrier) { return std::unexpected(carrier.error()); }
        return CarrierGrammar(std::make_shared<domain::TerrestrialMultiplex>(*carrier, default_bandwidth_hertz, std::nullopt));
    }

    std::array<std::string_view, most_fields> fields{};
    std::size_t count = 0;
    for (;;) {
        if (count == fields.size()) { return std::unexpected(CarrierError::syntax); }
        const auto separator = text.find(':');
        fields[count++] = text.substr(0, separator);
        if (fields[count - 1].empty()) { return std::unexpected(CarrierError::syntax); }
        if (separator == std::string_view::npos) { break; }
        text.remove_prefix(separator + 1);
    }

    if (count < 2) { return std::unexpected(CarrierError::syntax); }
    const TerrestrialParser terrestrial(domain::TerrestrialGeneration::first);
    const TerrestrialParser terrestrial_second(domain::TerrestrialGeneration::second);
    const CableParser cable;
    const SatelliteParser satellite;
    const AtscParser atsc;
    const std::array<std::pair<std::string_view, const CarrierParser*>, 5> parsers{{
        {"t", &terrestrial}, {"t2", &terrestrial_second}, {"c", &cable}, {"s", &satellite}, {"a", &atsc},
    }};
    const auto found = std::ranges::find(parsers, fields[0], &decltype(parsers)::value_type::first);
    if (found == parsers.end()) { return std::unexpected(CarrierError::unknown_kind); }
    const auto carrier = frequency(fields[1]);
    if (!carrier) { return std::unexpected(carrier.error()); }
    const auto parsed = found->second->parse(*carrier, std::span(fields).first(count));
    if (!parsed) { return std::unexpected(parsed.error()); }
    return CarrierGrammar(*parsed);
}

namespace {

/// @brief A carrier with the tuning it stands for.
using Tuned = std::pair<MultiplexKey, std::shared_ptr<const domain::Multiplex>>;

/// @brief Reads one entry of a list.
/// @param entry The carrier as written.
/// @param reader Reads the tuning of a carrier.
/// @return The carrier with its tuning, or the refusal.
std::expected<Tuned, CarrierError> read_one(const std::string& entry, MultiplexKeyReader& reader)
{
    const auto parsed = CarrierGrammar::parse(entry);
    if (!parsed) { return std::unexpected(parsed.error()); }
    auto carrier = parsed->multiplex();
    return Tuned{reader.read(*carrier), std::move(carrier)};
}

/// @brief Reads every entry of a list, in order, and stops at the first one outside the grammar.
/// @param entries The carriers as written.
/// @return The carriers with their identities, repeats included, or the refusal.
std::expected<std::vector<Tuned>, CarrierError> read_all(std::span<const std::string> entries)
{
    std::vector<Tuned> carriers;
    carriers.reserve(entries.size());
    MultiplexKeyReader reader;
    for (const auto& entry : entries) {
        auto one = read_one(entry, reader);
        if (!one) { return std::unexpected(one.error()); }
        carriers.push_back(std::move(*one));
    }
    return carriers;
}

/// @brief Keeps the first carrier of each tuning, without reordering.
/// @param read The carriers with their identities.
/// @return The carriers.
std::vector<std::shared_ptr<const domain::Multiplex>> first_of_each(const std::vector<Tuned>& read)
{
    std::vector<MultiplexKey> seen;
    std::vector<std::shared_ptr<const domain::Multiplex>> kept;
    for (const auto& [identity, carrier] : read) {
        if (std::ranges::contains(seen, identity)) { continue; }
        seen.push_back(identity);
        kept.push_back(carrier);
    }
    return kept;
}

} // namespace

std::expected<ExplicitCarrierPlan, CarrierError> ExplicitCarrierPlan::parse(std::span<const std::string> entries)
{
    auto read = read_all(entries);
    if (!read) { return std::unexpected(read.error()); }
    return ExplicitCarrierPlan(first_of_each(*read));
}

std::expected<ExplicitCarrierPlan, CarrierError> ExplicitCarrierPlan::choose(std::span<const std::string> entries)
{
    if (entries.empty() || entries.size() > most) { return std::unexpected(CarrierError::count); }
    // The first defect in entry order is the one named.
    MultiplexKeyReader reader;
    std::vector<MultiplexKey> seen;
    std::vector<std::shared_ptr<const domain::Multiplex>> kept;
    seen.reserve(entries.size());
    kept.reserve(entries.size());
    for (const auto& entry : entries) {
        auto one = read_one(entry, reader);
        if (!one) { return std::unexpected(one.error()); }
        if (std::ranges::contains(seen, one->first)) { return std::unexpected(CarrierError::duplicate); }
        seen.push_back(one->first);
        kept.push_back(std::move(one->second));
    }
    return ExplicitCarrierPlan(std::move(kept));
}

std::vector<CarrierAlternatives> ExplicitCarrierPlan::groups() const
{
    std::vector<CarrierAlternatives> result;
    result.reserve(carriers_.size());
    for (const auto& each : carriers_) { result.emplace_back(each); }
    return result;
}

} // namespace qvn::application
