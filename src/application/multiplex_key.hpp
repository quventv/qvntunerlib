#pragma once

#include <cstdint>
#include <optional>
#include <string_view>
#include <tuple>
#include <utility>

#include "domain/multiplex.hpp"

namespace qvn::application {

/// @brief Distinguishes the delivery systems that have different tuning parameters.
enum class MultiplexDelivery {
    /// @brief DVB-T.
    dvb_t,
    /// @brief DVB-T2.
    dvb_t2,
    /// @brief DVB-C.
    dvb_c,
    /// @brief DVB-S.
    dvb_s,
    /// @brief DVB-S2.
    dvb_s2,
    /// @brief ATSC.
    atsc,
};

/// @brief Gets the stable delivery-system code used by scan status.
/// @param delivery The delivery system.
/// @return The code, with static storage.
[[nodiscard]] constexpr std::string_view code_of(MultiplexDelivery delivery) noexcept
{
    switch (delivery) {
    case MultiplexDelivery::dvb_t: return "dvb_t";
    case MultiplexDelivery::dvb_t2: return "dvb_t2";
    case MultiplexDelivery::dvb_c: return "dvb_c";
    case MultiplexDelivery::dvb_s: return "dvb_s";
    case MultiplexDelivery::dvb_s2: return "dvb_s2";
    case MultiplexDelivery::atsc: return "atsc";
    }
    std::unreachable();
}

/// @brief Gets the name of a delivery system as a person writes it.
/// @param delivery The delivery system.
/// @return `DVB-T`, `DVB-T2`, `DVB-C`, `DVB-S`, `DVB-S2` or `ATSC`, with static storage; `unknown` for a value this version does not name.
[[nodiscard]] constexpr std::string_view display_name_of(MultiplexDelivery delivery) noexcept
{
    switch (delivery) {
    case MultiplexDelivery::dvb_t: return "DVB-T";
    case MultiplexDelivery::dvb_t2: return "DVB-T2";
    case MultiplexDelivery::dvb_c: return "DVB-C";
    case MultiplexDelivery::dvb_s: return "DVB-S";
    case MultiplexDelivery::dvb_s2: return "DVB-S2";
    case MultiplexDelivery::atsc: return "ATSC";
    }
    std::unreachable();
}

/// @brief Identifies the exact carrier a tuner locks to for sharing.
struct MultiplexKey {
    /// @brief Carrier frequency.
    domain::Frequency frequency;
    /// @brief Selected DVB-T2 pipe, if any.
    std::optional<domain::Plp> plp;
    /// @brief Satellite polarisation, if any.
    std::optional<domain::Polarisation> polarisation;
    /// @brief Delivery system including its generation.
    MultiplexDelivery delivery;
    /// @brief Terrestrial bandwidth (zero for other deliveries).
    std::uint32_t bandwidth_hertz;
    /// @brief Cable or satellite symbol rate (zero for other deliveries).
    std::uint32_t symbol_rate;

    /// @brief Initializes an exact identity from all tuning parameters.
    /// @param carrier The carrier frequency.
    /// @param pipe The DVB-T2 pipe, if any.
    /// @param pol The satellite polarisation, if any.
    /// @param kind The delivery system.
    /// @param bandwidth The terrestrial bandwidth, zero for other deliveries.
    /// @param symbols The cable or satellite symbol rate, zero for other deliveries.
    constexpr MultiplexKey(domain::Frequency carrier, std::optional<domain::Plp> pipe,
        std::optional<domain::Polarisation> pol, MultiplexDelivery kind,
        std::uint32_t bandwidth, std::uint32_t symbols) noexcept
        : frequency(carrier), plp(pipe), polarisation(pol),
          delivery(kind),
          bandwidth_hertz(bandwidth), symbol_rate(symbols) {}

    /// @brief Compares the complete tuning parameters, including generation and polarisation.
    /// @return `true` if every field is equal; otherwise, `false`.
    [[nodiscard]] friend constexpr bool operator==(const MultiplexKey&, const MultiplexKey&) noexcept = default;

    /// @brief Orders complete tuning parameters consistently with equality.
    /// @param left The first key.
    /// @param right The second key.
    /// @return The ordering of the two keys.
    [[nodiscard]] friend constexpr auto operator<=>(const MultiplexKey& left, const MultiplexKey& right) noexcept
    {
        return std::tie(left.frequency, left.delivery, left.plp, left.polarisation, left.bandwidth_hertz, left.symbol_rate)
            <=> std::tie(right.frequency, right.delivery, right.plp, right.polarisation, right.bandwidth_hertz, right.symbol_rate);
    }
};

/// @brief Reads the complete tuning identity of any multiplex.
class MultiplexKeyReader final : private domain::MultiplexVisitor<MultiplexKey> {
public:
    /// @brief Reads the key used to share a tuner.
    /// @param multiplex The carrier.
    /// @return The exact tuning identity.
    [[nodiscard]] MultiplexKey read(const domain::Multiplex& multiplex) { return multiplex.accept(*this); }

private:
    /// @inheritdoc
    MultiplexKey visit(const domain::TerrestrialMultiplex& multiplex) override
    {
        return {multiplex.frequency(), multiplex.plp(), std::nullopt,
            multiplex.generation() == domain::TerrestrialGeneration::second ? MultiplexDelivery::dvb_t2 : MultiplexDelivery::dvb_t,
            multiplex.bandwidth_hertz(), 0};
    }

    /// @inheritdoc
    MultiplexKey visit(const domain::CableMultiplex& multiplex) override
    {
        return {multiplex.frequency(), std::nullopt, std::nullopt, MultiplexDelivery::dvb_c, 0, multiplex.symbol_rate()};
    }

    /// @inheritdoc
    MultiplexKey visit(const domain::SatelliteMultiplex& multiplex) override
    {
        return {multiplex.frequency(), std::nullopt, multiplex.polarisation(),
            multiplex.generation() == domain::SatelliteGeneration::second ? MultiplexDelivery::dvb_s2 : MultiplexDelivery::dvb_s,
            0, multiplex.symbol_rate()};
    }

    /// @inheritdoc
    MultiplexKey visit(const domain::AtscMultiplex& multiplex) override
    {
        return {multiplex.frequency(), std::nullopt, std::nullopt, MultiplexDelivery::atsc, 0, 0};
    }
};

} // namespace qvn::application
