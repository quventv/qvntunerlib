#include "adapters/tsduck/nit_carrier_reader.hpp"

#include <algorithm>
#include <array>
#include <map>
#include <set>
#include <tuple>
#include <vector>

#include "adapters/tsduck/live_acquisition.hpp"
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

/// @brief Gets the polarisation a descriptor states.
/// @param value The polarisation of TSDuck.
/// @return The polarisation, or nothing for none, automatic or a value this build does not know.
std::optional<domain::Polarisation> polarisation(ts::Polarization value)
{
    switch (value) {
    case ts::POL_HORIZONTAL: return domain::Polarisation::horizontal;
    case ts::POL_VERTICAL: return domain::Polarisation::vertical;
    case ts::POL_LEFT: return domain::Polarisation::left;
    case ts::POL_RIGHT: return domain::Polarisation::right;
    case ts::POL_NONE:
    case ts::POL_AUTO: return std::nullopt;
    }
    // A value from a newer TSDuck names nothing here.
    return std::nullopt;
}

/// @brief Makes the carrier the delivery descriptors of a transport stream describe.
/// @param args What the descriptors said.
/// @return The carrier, or null when a field the system needs is missing or out of range, or for a system the library does not tune.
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

/// @brief Collects the PAT, the NIT it points to and the SDT of a live carrier.
class LiveNetworkTables final : private ts::TableHandlerInterface {
public:
    /// @brief Makes the collector.
    /// @param duck The decoder context; it outlives the collector.
    explicit LiveNetworkTables(ts::DuckContext& duck) : duck_(duck), demux_(duck, this)
    {
        demux_.addPID(ts::PID_PAT);
        demux_.addPID(ts::PID_NIT);
        demux_.addPID(ts::PID_SDT);
    }

    /// @brief Gives a packet to the demultiplexer.
    /// @param packet The packet.
    void feed(const ts::TSPacket& packet) { demux_.feedPacket(packet); }
    /// @brief Tells whether the tables are all in.
    /// @return True once the SDT is of the transport stream the PAT names and a NIT arrived.
    [[nodiscard]] bool complete() const noexcept { return pat_transport_ && nit && sdt && sdt->ts_id == *pat_transport_; }
    /// @brief The NIT of the actual network, once read.
    std::unique_ptr<ts::NIT> nit;
    /// @brief The SDT of the actual transport stream, once read.
    std::unique_ptr<ts::SDT> sdt;

private:
    /// @inheritdoc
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

/// @brief Names a group of pipes: the frequency, the width and the system identifier.
using PipeGroup = std::tuple<std::uint64_t, std::uint32_t, std::uint16_t>;

/// @brief Keeps each carrier once, in the order it was first described.
class CarrierSet final {
public:
    /// @brief Binds the set to the list it fills.
    /// @param carriers The list; it outlives this object.
    explicit CarrierSet(std::vector<Carrier>& carriers) noexcept : carriers_(carriers) {}

    /// @brief Adds a carrier unless it is absent or one with the same tuning was added.
    /// @param carrier The carrier, or null.
    void add(Carrier carrier)
    {
        if (carrier && unique_.insert(application::MultiplexKeyReader().read(*carrier)).second) { carriers_.push_back(std::move(carrier)); }
    }

private:
    std::vector<Carrier>& carriers_;
    std::set<application::MultiplexKey> unique_;
};

/// @brief Gets the bandwidth a terrestrial second generation descriptor announces.
/// @param t2 The descriptor.
/// @param base What the delivery descriptors of the same transport stream said.
/// @param fallback The bandwidth to take when nothing else says one, or zero.
/// @return The bandwidth in hertz, or zero when it cannot be told.
std::uint32_t t2_width(const ts::T2DeliverySystemDescriptor& t2, const ts::ModulationArgs& base, std::uint32_t fallback)
{
    if (t2.has_extension) {
        constexpr std::array widths{8'000'000u, 7'000'000u, 6'000'000u, 5'000'000u, 10'000'000u, 1'712'000u};
        return t2.bandwidth < widths.size() ? widths[t2.bandwidth] : 0;
    }
    if (base.bandwidth && *base.bandwidth <= UINT32_MAX) { return static_cast<std::uint32_t>(*base.bandwidth); }
    return fallback;
}

/// @brief Says whether the descriptors being read belong to the transport stream of the carrier being read.
enum class TransportRole {
    /// @brief Another transport stream of the network.
    other,
    /// @brief The transport stream of the carrier being read.
    current,
};

/// @brief Gets the frequencies a terrestrial second generation descriptor names.
/// @param t2 The descriptor.
/// @param base What the delivery descriptors of the same transport stream said.
/// @param current The carrier being read, taken when the descriptor names none and belongs to its own transport stream.
/// @param role Whether the descriptor belongs to the transport stream being read.
/// @return The frequencies, which may be none.
std::vector<std::uint64_t> t2_frequencies(const ts::T2DeliverySystemDescriptor& t2, const ts::ModulationArgs& base,
    const domain::Multiplex& current, TransportRole role)
{
    std::vector<std::uint64_t> frequencies;
    for (const auto& cell : t2.cells) {
        frequencies.insert(frequencies.end(), cell.centre_frequency.begin(), cell.centre_frequency.end());
        for (const auto& subcell : cell.subcells) { frequencies.push_back(subcell.transposer_frequency); }
    }
    if (frequencies.empty() && base.frequency) { frequencies.push_back(*base.frequency); }
    if (frequencies.empty() && role == TransportRole::current) { frequencies.push_back(current.frequency().hertz()); }
    return frequencies;
}

/// @brief Gathers the physical layer pipes that the terrestrial second generation descriptors of a network announce.
class T2Findings final {
public:
    /// @brief Reads the second generation descriptors of one transport stream.
    /// @param duck The decoder context.
    /// @param descriptors The descriptors of the transport stream.
    /// @param base What its delivery descriptors said.
    /// @param role Whether the transport stream is the one being read.
    /// @param requested The tuning of the carrier being read.
    /// @param current The carrier being read.
    /// @return Whether the transport stream holds a valid second generation descriptor.
    bool read(ts::DuckContext& duck, const ts::DescriptorList& descriptors, const ts::ModulationArgs& base, TransportRole role,
        const application::MultiplexKey& requested, const domain::Multiplex& current)
    {
        bool found = false;
        for (std::size_t index = 0; index < descriptors.count(); ++index) {
            const auto& descriptor = descriptors[index];
            if (descriptor.tag() != ts::DID_DVB_EXTENSION || descriptor.payloadSize() == 0 || descriptor.payload()[0] != ts::XDID_DVB_T2_DELIVERY) { continue; }
            const ts::T2DeliverySystemDescriptor t2(duck, descriptor);
            if (!t2.isValid()) { continue; }
            found = true;
            const auto width = t2_width(t2, base, role == TransportRole::current ? requested.bandwidth_hertz : 0);
            if (width != 0) { note(t2, width, t2_frequencies(t2, base, current, role), role, current.frequency().hertz()); }
        }
        return found;
    }

    /// @brief Describes the carriers the pipes make and says what the current carrier turned out to be.
    /// @param current The carrier being read.
    /// @param transport The transport stream being read, when it is known.
    /// @param requested The tuning of the carrier being read.
    /// @param carriers Receives the carriers.
    /// @param result Receives the facts about the current carrier.
    void publish(const domain::Multiplex& current, const std::optional<ts::TransportStreamId>& transport, const application::MultiplexKey& requested, CarrierSet& carriers,
        NitCarriers& result) const
    {
        for (const auto& [key, ps] : pipes_) {
            const auto [hertz, width, system] = key;
            const auto frequency = domain::Frequency::from_hertz(hertz).value();
            const bool current_frequency = hertz == current.frequency().hertz() &&
                (current_systems_.contains(system) || (!transport && requested.delivery == application::MultiplexDelivery::dvb_t2));
            if (current_frequency) {
                result.current_t2 = true;
                result.multiple_pipes |= ps.size() > 1;
            }
            if (ps.size() == 1) {
                carriers.add(std::make_shared<domain::TerrestrialMultiplex>(frequency, width, std::nullopt, domain::TerrestrialGeneration::second));
                continue;
            }
            for (const auto pipe : ps) {
                carriers.add(std::make_shared<domain::TerrestrialMultiplex>(frequency, width, domain::Plp::from(pipe).value(),
                    domain::TerrestrialGeneration::second));
            }
        }
        if (local_pipes_.size() == 1) { result.current_pipe = domain::Plp::from(*local_pipes_.begin()).value(); }
    }

private:
    /// @brief Records the pipe of a descriptor at each frequency it names.
    /// @param t2 The descriptor.
    /// @param width The bandwidth in hertz.
    /// @param frequencies The frequencies of the descriptor.
    /// @param role Whether the descriptor belongs to the transport stream being read.
    /// @param current_hertz The frequency of the carrier being read.
    void note(const ts::T2DeliverySystemDescriptor& t2, std::uint32_t width, const std::vector<std::uint64_t>& frequencies, TransportRole role,
        std::uint64_t current_hertz)
    {
        for (const auto hertz : frequencies) {
            if (!domain::Frequency::from_hertz(hertz)) { continue; }
            pipes_[{hertz, width, t2.T2_system_id}].insert(t2.plp_id);
            if (role == TransportRole::current && hertz == current_hertz) {
                current_systems_.insert(t2.T2_system_id);
                local_pipes_.insert(t2.plp_id);
            }
        }
    }

    std::map<PipeGroup, std::set<std::uint8_t>> pipes_;
    std::set<std::uint16_t> current_systems_;
    std::set<std::uint8_t> local_pipes_;
};

} // namespace

NitCarriers NitCarrierReader::read(ts::DuckContext& duck, const ts::NIT& nit, const domain::Multiplex& current,
    std::optional<ts::TransportStreamId> transport) const
{
    NitCarriers result;
    if (!nit.isValid()) { return result; }
    const auto requested = application::MultiplexKeyReader().read(current);
    CarrierSet carriers(result.carriers);
    T2Findings found;
    for (const auto& [id, stream] : nit.transports) {
        ts::ModulationArgs base;
        base.fromDeliveryDescriptors(duck, stream.descs, id.transport_stream_id);
        const auto role = transport && id == *transport ? TransportRole::current : TransportRole::other;
        if (!found.read(duck, stream.descs, base, role, requested, current)) { carriers.add(described_carrier(base)); }
    }
    found.publish(current, transport, requested, carriers, result);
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
    const application::SystemSteadyClock system;
    return read_live(duck, tuner, current, timeout, system, abort);
}

std::expected<NitCarriers, application::TunerError> NitCarrierReader::read_live(ts::DuckContext& duck, ts::Tuner& tuner, const domain::Multiplex& current,
    std::chrono::milliseconds timeout, const application::SteadyClock& clock, const ts::AbortInterface* abort) const
{
    LiveNetworkTables tables(duck);
    const NoAbort never;
    if (const auto acquired = LiveAcquisition(tuner, timeout, diagnostics_, abort ? *abort : never, clock).run(tables); !acquired) {
        return std::unexpected(acquired.error());
    }
    if (!tables.complete()) { return NitCarriers{}; }
    return read(duck, *tables.nit, current, ts::TransportStreamId(tables.sdt->ts_id, tables.sdt->onetw_id));
}

std::expected<void, application::TunerError> verify_pipe(std::optional<domain::Plp> selected,
    const NitCarriers& announced, PipeConfirmation confirmation)
{
    using application::TunerError;
    if (!selected && announced.multiple_pipes) { return std::unexpected(TunerError::plp_required); }
    if (selected && ((announced.current_pipe && announced.current_pipe != selected) ||
        (confirmation == PipeConfirmation::required && !announced.current_pipe))) {
        return std::unexpected(TunerError::plp_unsupported);
    }
    return {};
}

} // namespace qvn::adapters
