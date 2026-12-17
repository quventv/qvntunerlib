#pragma once

#include <expected>
#include <cstddef>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <utility>

#include "application/carrier_plan.hpp"

namespace qvn::application {

/// @brief Explains why carrier text was refused.
enum class CarrierError {
    /// @brief The field count or numeric syntax is not accepted.
    syntax,
    /// @brief A number is outside the carrier's representable range.
    range,
    /// @brief The delivery kind has no registered parser.
    unknown_kind,
    /// @brief A list of carriers names one tuning twice.
    duplicate,
    /// @brief A list of carriers is empty or longer than the limit.
    count,
};

/// @brief Gets the stable code of a carrier error.
/// @param error The error.
/// @return The diagnostic code.
[[nodiscard]] constexpr std::string_view code_of(CarrierError error) noexcept
{
    switch (error) {
    case CarrierError::syntax: return "carrier.syntax";
    case CarrierError::range: return "carrier.range";
    case CarrierError::unknown_kind: return "carrier.unknown_kind";
    case CarrierError::duplicate: return "carrier.duplicate";
    case CarrierError::count: return "carrier.count";
    }
    std::unreachable();
}

/// @brief Represents one parsed carrier, independent of its textual spelling.
class CarrierGrammar final {
public:
    /// @brief Parses t, t2, c, s, a or a legacy bare terrestrial frequency.
    /// @param text The carrier, with integral hertz, bandwidth and symbol rate.
    /// @return The carrier or the reason it was refused.
    [[nodiscard]] static std::expected<CarrierGrammar, CarrierError> parse(std::string_view text);

    /// @brief Gets the immutable multiplex described by the grammar.
    /// @return The multiplex.
    [[nodiscard]] std::shared_ptr<const domain::Multiplex> multiplex() const { return multiplex_; }

    /// @brief Writes the carrier in the full spelling of the grammar, which `parse` reads back to the same carrier.
    /// @return `t:<hz>:<bandwidth>`, `t2:<hz>:<bandwidth>[:<pipe>]`, `c:<hz>:<symbols>`, `s:<hz>:<h|v|l|r>:<symbols>[:2]` or `a:<hz>`.
    [[nodiscard]] std::string text() const;

private:
    /// @brief Holds a carrier already read.
    /// @param multiplex The carrier.
    explicit CarrierGrammar(std::shared_ptr<const domain::Multiplex> multiplex) : multiplex_(std::move(multiplex)) {}
    std::shared_ptr<const domain::Multiplex> multiplex_;
};

/// @brief Holds a checked list of explicitly named carriers.
class ExplicitCarrierPlan final : public CarrierPlan {
public:
    /// @brief Parses each carrier, rejecting the entire list on the first invalid one.
    /// @param entries The carriers in their requested order.
    /// @return The checked list, deduplicated without reordering, or the refusal.
    [[nodiscard]] static std::expected<ExplicitCarrierPlan, CarrierError> parse(std::span<const std::string> entries);

    /// @brief Parses the carriers of a request: each its own group, none named twice.
    /// @param entries The carriers in their requested order, from one to `most` of them.
    /// @return The list, or the refusal: `CarrierError::count` for none or more than `most`, `CarrierError::duplicate` for a tuning named twice,
    /// and the grammar error of the first carrier outside the grammar.
    [[nodiscard]] static std::expected<ExplicitCarrierPlan, CarrierError> choose(std::span<const std::string> entries);

    /// @brief The most carriers a request may list.
    static constexpr std::size_t most = 64;

    /// @inheritdoc
    [[nodiscard]] std::vector<CarrierAlternatives> groups() const override;

private:
    /// @brief Holds the carriers of a list already checked.
    /// @param carriers The carriers, in order.
    explicit ExplicitCarrierPlan(std::vector<std::shared_ptr<const domain::Multiplex>> carriers) : carriers_(std::move(carriers)) {}
    std::vector<std::shared_ptr<const domain::Multiplex>> carriers_;
};

} // namespace qvn::application
