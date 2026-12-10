#include "adapters/tsduck/nit_carrier_reader.hpp"

#include <algorithm>
#include <array>
#include <map>
#include <set>
#include <tuple>

#include "application/multiplex_key.hpp"
#include "tsDID.h"
#include "tsModulationArgs.h"
#include "tsNIT.h"
#include "tsT2DeliverySystemDescriptor.h"
#include "tsTSScanner.h"
#include "tsSectionDemux.h"
#include "tsBinaryTable.h"
#include "tsPAT.h"
#include "tsSDT.h"
#include "tsTSPacket.h"
#include "tsTuner.h"
#include "tsAbortInterface.h"

namespace qvn::adapters {
namespace {

using Carrier = std::shared_ptr<const domain::Multiplex>;

std::optional<domain::Polarisation> polarisation(ts::Polarization value)
{
    switch (value) {
    case ts::POL_HORIZONTAL: return domain::Polarisation::horizontal;
    case ts::POL_VERTICAL: return domain::Polarisation::vertical;
    case ts::POL_LEFT: return domain::Polarisation::left;
    case ts::POL_RIGHT: return domain::Polarisation::right;
    default: return std::nullopt;
    }
}

Carrier described_carrier(const ts::ModulationArgs& args)
{
    if (!args.frequency || !args.delivery_system) { return {}; }
    const auto frequency = domain::Frequency::from_hertz(*args.frequency);
    if (!frequency) { return {}; }
    const auto delivery = *args.delivery_system;
    if (delivery == ts::DS_DVB_T || delivery == ts::DS_DVB_T2) {
        if (!args.bandwidth || *args.bandwidth == 0 || *args.bandwidth > UINT32_MAX) { return {}; }
        return std::make_shared<domain::TerrestrialMultiplex>(*frequency, static_cast<std::uint32_t>(*args.bandwidth), std::nullopt,
            delivery == ts::DS_DVB_T2 ? domain::TerrestrialGeneration::second : domain::TerrestrialGeneration::first);
    }
    if (delivery == ts::DS_DVB_C && args.symbol_rate && *args.symbol_rate != 0) {
        return std::make_shared<domain::CableMultiplex>(*frequency, *args.symbol_rate);
    }
    if ((delivery == ts::DS_DVB_S || delivery == ts::DS_DVB_S2) && args.symbol_rate && *args.symbol_rate != 0 && args.polarity) {
        if (const auto pol = polarisation(*args.polarity)) {
            return std::make_shared<domain::SatelliteMultiplex>(*frequency, *pol, *args.symbol_rate,
                delivery == ts::DS_DVB_S2 ? domain::SatelliteGeneration::second : domain::SatelliteGeneration::first);
        }
    }
    return {};
}

class LiveNetworkTables final : private ts::TableHandlerInterface {
public:
    explicit LiveNetworkTables(ts::DuckContext& duck) : duck_(duck), demux_(duck, this)
    {
        demux_.addPID(ts::PID_PAT);
        demux_.addPID(ts::PID_NIT);
        demux_.addPID(ts::PID_SDT);
    }

    void feed(const ts::TSPacket& packet) { demux_.feedPacket(packet); }
    [[nodiscard]] bool complete() const noexcept { return pat_transport_ && nit && sdt && sdt->ts_id == *pat_transport_; }
    std::unique_ptr<ts::NIT> nit;
    std::unique_ptr<ts::SDT> sdt;

private:
    void handleTable(ts::SectionDemux&, const ts::BinaryTable& table) override
    {
        if (table.tableId() == ts::TID_PAT) {
            const ts::PAT pat(duck_, table);
            if (pat.isValid()) {
                pat_transport_ = pat.ts_id;
                if (pat.nit_pid != nit_pid_) {
                    if (nit_pid_ != ts::PID_NULL) { demux_.removePID(nit_pid_); }
                    nit_pid_ = pat.nit_pid;
                    if (nit_pid_ != ts::PID_NULL) { demux_.addPID(nit_pid_); }
                    nit.reset();
                }
            }
        } else if (table.tableId() == ts::TID_NIT_ACT) {
            auto read = std::make_unique<ts::NIT>(duck_, table);
            if (read->isValid()) { nit = std::move(read); }
        } else if (table.tableId() == ts::TID_SDT_ACT) {
            auto read = std::make_unique<ts::SDT>(duck_, table);
            if (read->isValid()) { sdt = std::move(read); }
        }
    }

    ts::DuckContext& duck_;
    ts::SectionDemux demux_;
    ts::PID nit_pid_ = ts::PID_NIT;
    std::optional<std::uint16_t> pat_transport_;
};

class ReceiveTimeoutScope final {
public:
    ReceiveTimeoutScope(ts::Tuner& tuner, std::chrono::milliseconds wait)
        : tuner_(tuner), previous_(tuner.receiveTimeout()), installed_(tuner.setReceiveTimeout(wait)) {}
    ~ReceiveTimeoutScope() { static_cast<void>(restore()); }
    [[nodiscard]] bool installed() const noexcept { return installed_; }
    [[nodiscard]] bool restore() noexcept
    {
        if (!installed_) { return true; }
        installed_ = false;
        try { return tuner_.setReceiveTimeout(previous_); } catch (...) { return false; }
    }
private:
    ts::Tuner& tuner_;
    std::chrono::milliseconds previous_;
    bool installed_;
};
using PipeGroup = std::tuple<std::uint64_t, std::uint32_t, std::uint16_t>;

} // namespace

NitCarriers NitCarrierReader::read(ts::DuckContext& duck, const ts::NIT& nit, const domain::Multiplex& current,
    std::optional<ts::TransportStreamId> transport) const
{
    NitCarriers result;
    if (!nit.isValid()) { return result; }
    const auto requested = application::MultiplexKeyReader().read(current);
    std::set<application::MultiplexKey> unique;
    std::map<PipeGroup, std::set<std::uint8_t>> pipes;
    std::set<std::uint16_t> current_systems;
    std::set<std::uint8_t> local_pipes;
    const auto append = [&](Carrier carrier) {
        if (carrier && unique.insert(application::MultiplexKeyReader().read(*carrier)).second) {
            result.carriers.push_back(std::move(carrier));
        }
    };

    for (const auto& [id, stream] : nit.transports) {
        ts::ModulationArgs base;
        base.fromDeliveryDescriptors(duck, stream.descs, id.transport_stream_id);
        const bool local = transport && id == *transport;
        bool has_t2 = false;
        for (std::size_t index = 0; index < stream.descs.count(); ++index) {
            const auto& descriptor = stream.descs[index];
            if (descriptor.tag() != ts::DID_DVB_EXTENSION || descriptor.payloadSize() == 0 ||
                descriptor.payload()[0] != ts::XDID_DVB_T2_DELIVERY) { continue; }
            const ts::T2DeliverySystemDescriptor t2(duck, descriptor);
            if (!t2.isValid()) { continue; }
            has_t2 = true;
            std::uint32_t width = 0;
            if (t2.has_extension) {
                constexpr std::array widths{8'000'000u, 7'000'000u, 6'000'000u, 5'000'000u, 10'000'000u, 1'712'000u};
                if (t2.bandwidth >= widths.size()) { continue; }
                width = widths[t2.bandwidth];
            } else if (base.bandwidth && *base.bandwidth <= UINT32_MAX) {
                width = static_cast<std::uint32_t>(*base.bandwidth);
            } else if (local) {
                width = requested.bandwidth_hertz;
            }
            if (width == 0) { continue; }
            std::vector<std::uint64_t> frequencies;
            for (const auto& cell : t2.cells) {
                frequencies.insert(frequencies.end(), cell.centre_frequency.begin(), cell.centre_frequency.end());
                for (const auto& subcell : cell.subcells) { frequencies.push_back(subcell.transposer_frequency); }
            }
            if (frequencies.empty() && base.frequency) { frequencies.push_back(*base.frequency); }
            if (frequencies.empty() && local) { frequencies.push_back(current.frequency().hertz()); }
            for (const auto hertz : frequencies) {
                if (!domain::Frequency::from_hertz(hertz)) { continue; }
                pipes[{hertz, width, t2.T2_system_id}].insert(t2.plp_id);
                if (local && hertz == current.frequency().hertz()) {
                    current_systems.insert(t2.T2_system_id);
                    local_pipes.insert(t2.plp_id);
                }
            }
        }
        if (!has_t2) { append(described_carrier(base)); }
    }
    for (const auto& [key, ps] : pipes) {
        const auto [hertz, width, system] = key;
        const auto frequency = domain::Frequency::from_hertz(hertz).value();
        const bool current_frequency = hertz == current.frequency().hertz() &&
            (current_systems.contains(system) || (!transport && requested.delivery == application::MultiplexDelivery::dvb_t2));
        if (current_frequency) {
            result.current_t2 = true;
            result.multiple_pipes |= ps.size() > 1;
        }
        if (ps.size() == 1) {
            append(std::make_shared<domain::TerrestrialMultiplex>(frequency, width, std::nullopt, domain::TerrestrialGeneration::second));
        } else {
            for (const auto pipe : ps) {
                append(std::make_shared<domain::TerrestrialMultiplex>(frequency, width, domain::Plp::from(pipe).value(),
                    domain::TerrestrialGeneration::second));
            }
        }
    }
    if (local_pipes.size() == 1) { result.current_pipe = domain::Plp::from(*local_pipes.begin()).value(); }
    return result;
}

NitCarriers NitCarrierReader::read(ts::DuckContext& duck, const ts::TSScanner& scanner, const domain::Multiplex& current) const
{
    std::shared_ptr<ts::NIT> nit;
    std::shared_ptr<ts::SDT> sdt;
    scanner.getNIT(nit);
    scanner.getSDT(sdt);
    if (!nit) { return {}; }
    const auto id = sdt ? std::optional(ts::TransportStreamId(sdt->ts_id, sdt->onetw_id)) : std::nullopt;
    return read(duck, *nit, current, id);
}

std::expected<NitCarriers, application::TunerError> NitCarrierReader::read_live(ts::DuckContext& duck, ts::Tuner& tuner, const domain::Multiplex& current,
    std::chrono::milliseconds timeout, const ts::AbortInterface* abort) const
{
    if (timeout <= std::chrono::milliseconds::zero()) { return std::unexpected(application::TunerError::failed); }
    const auto slice = std::min(timeout, std::chrono::milliseconds(500));
    ReceiveTimeoutScope receiving(tuner, slice);
    if (!receiving.installed()) { return std::unexpected(application::TunerError::failed); }
    LiveNetworkTables tables(duck);
    std::vector<ts::TSPacket> buffer(512);
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    bool configured = true;
    while (!tables.complete() && std::chrono::steady_clock::now() < deadline && !(abort && abort->aborting())) {
        const auto started = std::chrono::steady_clock::now();
        const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - started);
        if (remaining <= std::chrono::milliseconds::zero()) { break; }
        const auto wait = std::min(slice, remaining);
        if (wait != tuner.receiveTimeout() && !tuner.setReceiveTimeout(wait)) {
            configured = false;
            break;
        }
        const auto count = tuner.receive(buffer.data(), buffer.size(), abort);
        if (count == 0) {
            if ((abort && abort->aborting()) || !tuner.isOpen() ||
                std::chrono::steady_clock::now() - started < std::max(wait / 2, std::chrono::milliseconds(1))) { break; }
            continue;
        }
        for (std::size_t at = 0; at < count && !tables.complete(); ++at) {
            tables.feed(buffer[at]);
        }
    }
    if (!receiving.restore() || !configured) { return std::unexpected(application::TunerError::failed); }
    if (abort && abort->aborting()) { return std::unexpected(application::TunerError::cancelled); }
    if (!tables.complete()) { return NitCarriers{}; }
    return read(duck, *tables.nit, current, ts::TransportStreamId(tables.sdt->ts_id, tables.sdt->onetw_id));
}
std::expected<void, application::TunerError> verify_pipe(std::optional<domain::Plp> selected,
    const NitCarriers& announced, bool require_confirmation)
{
    using application::TunerError;
    if (!selected && announced.multiple_pipes) { return std::unexpected(TunerError::plp_required); }
    if (selected && ((announced.current_pipe && announced.current_pipe != selected) ||
        (require_confirmation && !announced.current_pipe))) {
        return std::unexpected(TunerError::plp_unsupported);
    }
    return {};
}

} // namespace qvn::adapters
