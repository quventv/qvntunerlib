#pragma once

/// @file
/// @brief Defines what a scan is asked to visit: the plans of the plan table with what is known of them, and carriers chosen by the caller.

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "qvntuner/error.hpp"
#include "qvntuner/export.hpp"

namespace qvntuner {

/// @brief Describes one plan of the plan table.
struct PlanInfo {
    /// @brief The name a scan asks for the plan by; lowercase letters, digits and hyphens.
    std::string name;
    /// @brief A stable name in English, never translated, for a caller to show next to the name, such as `Europe, DVB-T and DVB-T2`.
    std::string title;
    /// @brief The countries the plan covers, as ISO 3166-1 alpha-2 codes in capitals, in alphabetical order; the library does not translate them. A country may be covered by a regional plan and by its own.
    /// A plan that names no country gives an empty list.
    std::vector<std::string> countries;
    /// @brief The reception systems the plan tries, such as `DVB-T`, `DVB-T2` or `ATSC`, in the order it tries them.
    std::vector<std::string> systems;
    /// @brief The number of carrier groups, the frequencies a scan of the plan visits.
    std::size_t carriers;
    /// @brief The longest a scan of the plan takes when nothing locks: for each group, the number of its alternatives times `Options::lock_wait`.
    /// @details An estimate for a caller to show: a carrier that locks takes the time its tables need, which the estimate does not add.
    std::chrono::seconds estimated;
};

/// @brief One carrier chosen by the caller, checked.
/// @details The grammar is the one of `--carrier` and `carrier=` in `docs/host-configuration.md`: bare hertz for DVB-T of 8 MHz,
/// `t:<hz>:<bandwidth>`, `t2:<hz>:<bandwidth>[:<plp>]`, `c:<hz>:<symbols/s>`, `s:<hz>:<h|v|l|r>:<symbols/s>[:2]` or `a:<hz>`. A value of
/// this class is always in that grammar, so a function that takes one cannot be handed a text it would refuse.
class QVNTUNER_API CarrierSpec {
public:
    /// @brief Reads a carrier from its text.
    /// @param text The text.
    /// @return The carrier, or `Error::invalid_carrier` for a text outside the grammar, a frequency or a width the system does not take,
    /// or a symbol rate or a pipe out of range.
    [[nodiscard]] static std::expected<CarrierSpec, Error> parse(std::string_view text);

    /// @brief Gets the frequency of the carrier.
    /// @return The frequency, in hertz.
    [[nodiscard]] std::uint64_t frequency_hz() const noexcept;

    /// @brief Gets the carrier in the full spelling of the grammar, the one `parse` accepts back: bare hertz becomes `t:<hz>:8000000`.
    /// @return The text, valid as long as this value lives.
    [[nodiscard]] const std::string& text() const noexcept;

    /// @brief Compares two carriers by the whole tuning identity: system, frequency, bandwidth or symbol rate, polarisation and pipe, which the full spelling carries.
    /// @param left The first carrier.
    /// @param right The second carrier.
    /// @return `true` if both name the same tuning.
    [[nodiscard]] friend bool operator==(const CarrierSpec& left, const CarrierSpec& right) noexcept { return left.text_ == right.text_; }

private:
    explicit CarrierSpec(std::string text, std::uint64_t frequency_hz) noexcept;

    std::string text_;
    std::uint64_t frequency_hz_;
};

/// @brief Asks the scan of the plan the session is configured with, which resumes an interrupted scan of that plan.
struct ConfiguredPlan {};

/// @brief Asks the scan of one plan of the plan table by its name; it never resumes an interrupted scan.
/// @details The constructor is explicit so that a text converts to no `ScanRequest`: `Session::start_scan("uk")` names the plan through the
/// overload that takes a name, and only `NamedPlan{"uk"}` asks through a request.
class NamedPlan {
public:
    /// @brief Names the plan.
    /// @param name The name, as `PlanInfo::name` gives it.
    explicit NamedPlan(std::string name) noexcept : name_(std::move(name)) {}

    /// @brief Gets the name.
    /// @return The name, valid as long as this value lives.
    [[nodiscard]] const std::string& name() const noexcept { return name_; }

private:
    std::string name_;
};

/// @brief Asks the scan of carriers the caller chose, each as its own group, in the order given.
class QVNTUNER_API ChosenCarriers {
public:
    /// @brief The most carriers a request may hold; the scan keeps the same bound on the groups it discovers.
    static constexpr std::size_t most = 64;

    /// @brief Makes the request.
    /// @param carriers The carriers, at least one and at most `most`, none naming the same tuning as another.
    /// @return The request, or `Error::invalid_carrier` for an empty list, one longer than `most` or a repeated tuning.
    [[nodiscard]] static std::expected<ChosenCarriers, Error> make(std::vector<CarrierSpec> carriers);

    /// @brief Gets the carriers.
    /// @return The carriers, in the order given, valid as long as this value lives.
    [[nodiscard]] const std::vector<CarrierSpec>& carriers() const noexcept;

private:
    explicit ChosenCarriers(std::vector<CarrierSpec> carriers) noexcept;

    std::vector<CarrierSpec> carriers_;
};

/// @brief What a scan is asked to visit: the configured plan, a plan by name or carriers the caller chose.
/// @details A variant, so that a fourth kind is a change every caller that visits it is told of by its compiler, and so that a request
/// that names a plan and carriers at once cannot be written.
using ScanRequest = std::variant<ConfiguredPlan, NamedPlan, ChosenCarriers>;

} // namespace qvntuner
