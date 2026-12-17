#pragma once

#include <concepts>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <utility>

#include "domain/frequency.hpp"
#include "domain/plp.hpp"
#include "domain/visitation.hpp"

namespace qvn::domain {

class TerrestrialMultiplex;
class CableMultiplex;
class SatelliteMultiplex;
class AtscMultiplex;

/// @brief Names how a satellite signal is polarised; one frequency carries a multiplex on each.
enum class Polarisation {
    /// @brief Linear, horizontal.
    horizontal,
    /// @brief Linear, vertical.
    vertical,
    /// @brief Circular, left.
    left,
    /// @brief Circular, right.
    right,
};

/// @brief The kinds of multiplex, one per delivery.
using MultiplexKinds = KindList<TerrestrialMultiplex, CableMultiplex, SatelliteMultiplex, AtscMultiplex>;

/// @brief Answers one question about a multiplex, once per kind of delivery.
/// @tparam Result The type of the answer: a value, never `void` or a reference.
template <std::movable Result>
using MultiplexVisitor = Visitor<Result, MultiplexKinds>;

/// @brief Represents one carrier a tuner locks to, with what its delivery needs to lock.
class Multiplex : public Visitable<MultiplexKinds> {
public:
    /// @brief Gets the carrier frequency.
    /// @return The frequency.
    [[nodiscard]] Frequency frequency() const noexcept { return frequency_; }

protected:
    /// @brief Makes a multiplex on a carrier.
    /// @param frequency The carrier frequency.
    explicit Multiplex(Frequency frequency) noexcept : frequency_(frequency) {}

    Multiplex(const Multiplex&) = default;
    Multiplex& operator=(const Multiplex&) = default;

private:
    /// @brief The carrier frequency.
    Frequency frequency_;
};

/// @brief Names the generation of a terrestrial broadcast.
enum class TerrestrialGeneration {
    /// @brief DVB-T.
    first,
    /// @brief DVB-T2, optionally naming a pipe.
    second,
};

/// @brief Represents a DVB-T or DVB-T2 multiplex.
class TerrestrialMultiplex final : public Multiplex {
public:
    /// @brief Makes a terrestrial multiplex.
    /// @param frequency The carrier frequency.
    /// @param bandwidth_hertz The channel bandwidth in hertz.
    /// @param plp The selected pipe, or none for automatic selection.
    /// @param generation The generation; a selected pipe always implies DVB-T2.
    TerrestrialMultiplex(Frequency frequency, std::uint32_t bandwidth_hertz, std::optional<Plp> plp,
        TerrestrialGeneration generation = TerrestrialGeneration::first) noexcept
        : Multiplex(frequency), bandwidth_hertz_(bandwidth_hertz), plp_(plp),
          generation_(plp ? TerrestrialGeneration::second : generation)
    {
    }

    /// @brief Gets the channel bandwidth.
    /// @return The bandwidth in hertz.
    [[nodiscard]] std::uint32_t bandwidth_hertz() const noexcept { return bandwidth_hertz_; }

    /// @brief Gets the pipe a second-generation multiplex is read from.
    /// @return The pipe, or none when not selected.
    [[nodiscard]] std::optional<Plp> plp() const noexcept { return plp_; }

    /// @brief Gets whether the multiplex is DVB-T or DVB-T2.
    /// @return The generation.
    [[nodiscard]] TerrestrialGeneration generation() const noexcept { return generation_; }

protected:
    /// @inheritdoc
    void dispatch_to(const DispatchBase& dispatch) const override { dispatch.on(*this); }

private:
    /// @brief The channel bandwidth in hertz.
    std::uint32_t bandwidth_hertz_;
    /// @brief The selected pipe.
    std::optional<Plp> plp_;
    /// @brief The generation.
    TerrestrialGeneration generation_;
};

/// @brief Represents a DVB-C multiplex.
class CableMultiplex final : public Multiplex {
public:
    /// @brief Makes a cable multiplex.
    /// @param frequency The carrier frequency.
    /// @param symbol_rate The symbol rate in symbols per second.
    CableMultiplex(Frequency frequency, std::uint32_t symbol_rate) noexcept : Multiplex(frequency), symbol_rate_(symbol_rate) {}

    /// @brief Gets the symbol rate.
    /// @return The rate in symbols per second.
    [[nodiscard]] std::uint32_t symbol_rate() const noexcept { return symbol_rate_; }

protected:
    /// @inheritdoc
    void dispatch_to(const DispatchBase& dispatch) const override { dispatch.on(*this); }

private:
    /// @brief The symbol rate in symbols per second.
    std::uint32_t symbol_rate_;
};

/// @brief Names the generation of a satellite broadcast.
enum class SatelliteGeneration {
    /// @brief DVB-S.
    first,
    /// @brief DVB-S2.
    second,
};

/// @brief Represents a DVB-S or DVB-S2 multiplex on a transponder.
class SatelliteMultiplex final : public Multiplex {
public:
    /// @brief Makes a satellite multiplex.
    /// @param frequency The transponder frequency, before any block converter.
    /// @param polarisation The polarisation it is sent on.
    /// @param symbol_rate The symbol rate in symbols per second.
    /// @param generation The generation.
    SatelliteMultiplex(Frequency frequency, Polarisation polarisation, std::uint32_t symbol_rate, SatelliteGeneration generation) noexcept
        : Multiplex(frequency), polarisation_(polarisation), symbol_rate_(symbol_rate), generation_(generation)
    {
    }

    /// @brief Gets the polarisation.
    /// @return The polarisation.
    [[nodiscard]] Polarisation polarisation() const noexcept { return polarisation_; }

    /// @brief Gets the symbol rate.
    /// @return The rate in symbols per second.
    [[nodiscard]] std::uint32_t symbol_rate() const noexcept { return symbol_rate_; }

    /// @brief Gets whether the multiplex is DVB-S or DVB-S2.
    /// @return The generation.
    [[nodiscard]] SatelliteGeneration generation() const noexcept { return generation_; }

protected:
    /// @inheritdoc
    void dispatch_to(const DispatchBase& dispatch) const override { dispatch.on(*this); }

private:
    /// @brief The polarisation.
    Polarisation polarisation_;
    /// @brief The symbol rate in symbols per second.
    std::uint32_t symbol_rate_;
    /// @brief The generation.
    SatelliteGeneration generation_;
};

/// @brief Represents a terrestrial ATSC multiplex, whose frequency says all a tuner needs.
class AtscMultiplex final : public Multiplex {
public:
    /// @brief Makes an ATSC multiplex.
    /// @param frequency The carrier frequency.
    explicit AtscMultiplex(Frequency frequency) noexcept : Multiplex(frequency) {}

protected:
    /// @inheritdoc
    void dispatch_to(const DispatchBase& dispatch) const override { dispatch.on(*this); }
};

} // namespace qvn::domain
