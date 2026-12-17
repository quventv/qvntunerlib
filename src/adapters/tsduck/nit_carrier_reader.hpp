#pragma once

#include <chrono>
#include <memory>
#include <optional>
#include <vector>

#include "adapters/tsduck/pipe_confirmation.hpp"
#include "application/diagnostics.hpp"
#include "application/silent_diagnostics.hpp"
#include "application/steady_clock.hpp"
#include "application/tuner.hpp"
#include "domain/multiplex.hpp"
#include "tsTransportStreamId.h"

namespace ts { class AbortInterface; class DuckContext; class NIT; class TSScanner; class Tuner; }

namespace qvn::adapters {

/// @brief A delivery-descriptor scan of the current transport's network.
struct NitCarriers {
    /// @brief Additional exact carriers announced by the network.
    std::vector<std::shared_ptr<const domain::Multiplex>> carriers;
    /// @brief The current transport is announced as DVB-T2.
    bool current_t2 = false;
    /// @brief The physical carrier and T2 system announce multiple pipes.
    bool multiple_pipes = false;
    /// @brief Unique pipe for the actual transport, if identifiable.
    std::optional<domain::Plp> current_pipe;
};

/// @brief Reads delivery descriptors, excluding invalid frequencies and unknown modulation parameters.
class NitCarrierReader final {
public:
    /// @brief Makes a reader whose live reading writes no line.
    NitCarrierReader() noexcept : diagnostics_(quiet_) {}

    /// @brief Makes a reader whose live reading writes its lines to a sink.
    /// @param diagnostics Takes the lines; it outlives the reader.
    explicit NitCarrierReader(application::Diagnostics& diagnostics) noexcept : diagnostics_(diagnostics) {}

    NitCarrierReader(const NitCarrierReader&) = delete;
    NitCarrierReader& operator=(const NitCarrierReader&) = delete;

    /// @brief Decodes a valid NIT using the requested carrier as fallback.
    /// @param duck The decoder context.
    /// @param nit The network table.
    /// @param current The requested carrier, used only for the current transport's frequency fallback.
    /// @param transport The current transport identity, when the SDT identifies it.
    /// @return The network evidence; none for an invalid table.
    [[nodiscard]] NitCarriers read(ts::DuckContext& duck, const ts::NIT& nit,
        const domain::Multiplex& current, std::optional<ts::TransportStreamId> transport) const;

    /// @brief Reads the NIT and actual SDT identity from a scanner.
    /// @param duck The decoder context.
    /// @param scanner The scanner that holds the tables.
    /// @param current The requested carrier, used only for the current transport's frequency fallback.
    /// @return The network evidence; none when the scanner holds no NIT.
    [[nodiscard]] NitCarriers read(ts::DuckContext& duck, const ts::TSScanner& scanner,
        const domain::Multiplex& current) const;

    /// @brief Reads NIT/SDT from an already-running stream without changing its lifecycle.
    /// @param duck The decoder context.
    /// @param tuner The tuner, already started; its receive timeout is put back.
    /// @param current The requested carrier.
    /// @param timeout The most time to spend.
    /// @param abort The optional cancellation role.
    /// @return The network evidence, cancellation, or a timeout configuration or restoration failure.
    [[nodiscard]] std::expected<NitCarriers, application::TunerError> read_live(ts::DuckContext& duck, ts::Tuner& tuner,
        const domain::Multiplex& current, std::chrono::milliseconds timeout, const ts::AbortInterface* abort = nullptr) const;

    /// @brief Reads NIT/SDT from an already-running stream, measuring the time on a clock of the caller.
    /// @param duck The decoder context.
    /// @param tuner The tuner, already started; its receive timeout is put back.
    /// @param current The requested carrier.
    /// @param timeout The most time to spend, measured on clock.
    /// @param clock The clock the deadline and each receive are measured on; it outlives the call.
    /// @param abort The optional cancellation role.
    /// @return As the overload that uses the clock of the system.
    [[nodiscard]] std::expected<NitCarriers, application::TunerError> read_live(ts::DuckContext& duck, ts::Tuner& tuner,
        const domain::Multiplex& current, std::chrono::milliseconds timeout, const application::SteadyClock& clock, const ts::AbortInterface* abort) const;

private:
    application::SilentDiagnostics quiet_;
    application::Diagnostics& diagnostics_;
};

/// @brief Verifies a requested pipe against the announced actual transport.
/// @param selected The requested pipe, if any.
/// @param announced The network evidence.
/// @param confirmation Whether an unreported selected pipe is a refusal.
/// @return Nothing, plp_required for no pipe asked where the network announces several, or plp_unsupported for a pipe the network contradicts or, when confirmation is required, does not report.
[[nodiscard]] std::expected<void, application::TunerError> verify_pipe(std::optional<domain::Plp> selected,
    const NitCarriers& announced, PipeConfirmation confirmation);

} // namespace qvn::adapters
