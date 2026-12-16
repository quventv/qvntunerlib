#include "adapters/tsduck/tsduck_tuner.hpp"

#include <expected>
#include <memory>
#include <optional>
#include <utility>
#include <stdexcept>

#include "adapters/tsduck/channel_numbers.hpp"
#include "adapters/tsduck/service_details_reader.hpp"
#include "adapters/tsduck/tsduck_session.hpp"
#include "adapters/native_carrier_wire.hpp"
#include "adapters/tsduck/nit_carrier_reader.hpp"
#include "adapters/tsduck/tsduck_platform.hpp"
#include "application/no_service_table.hpp"
#include "tsNIT.h"
#include "tsPAT.h"
#include "tsSDT.h"
#include "tsVCT.h"
#include "tsService.h"
#include "tsTSScanner.h"

namespace qvn::adapters {

using application::TunerError;

namespace {

/// @brief Reads the channel numbers the NIT of a scan holds.
/// @param scanner The scanner that holds the tables.
/// @return The numbers; none when the scanner holds no NIT.
ChannelNumbers channel_numbers_of(const ts::TSScanner& scanner)
{
    std::shared_ptr<ts::NIT> nit;
    scanner.getNIT(nit);
    ChannelNumbers channels;
    if (nit) { channels.read(*nit); }
    return channels;
}

/// @brief Gets the channel number of a service: the one TSDuck read, unless the network marks the service hidden.
/// @param service The service.
/// @param channels The numbers the NIT holds.
/// @return The number, or nothing when TSDuck read none, the network hides the service or the number is out of range.
std::optional<domain::Lcn> lcn_of(const ts::Service& service, const ChannelNumbers& channels)
{
    if (!service.hasLCN() || channels.hidden(service.getONId(), service.getTSId(), service.getId())) { return std::nullopt; }
    if (const auto lcn = domain::Lcn::from(service.getLCN())) { return *lcn; }
    return std::nullopt;
}

/// @brief Gets the table that names the services of a scan.
/// @details The scanner names a service by its identifier alone, so an SDT whose transport stream is not the one the PAT belongs to would name
/// the services of another stream; it counts as no table.
/// @param scanner The scanner that holds the tables.
/// @return The SDT, null on ATSC where the VCT names the services; nothing when no table names them.
std::optional<std::shared_ptr<ts::SDT>> service_table_of(const ts::TSScanner& scanner)
{
    std::shared_ptr<ts::SDT> sdt;
    scanner.getSDT(sdt);
    std::shared_ptr<ts::PAT> pat;
    scanner.getPAT(pat);
    if (sdt && pat && sdt->ts_id != pat->ts_id) { sdt.reset(); }
    std::shared_ptr<ts::VCT> vct;
    scanner.getVCT(vct);
    if (!sdt && !vct) { return std::nullopt; }
    return sdt;
}

/// @brief Refuses a carrier whose services no table names, so they never take the numbers of named ones.
/// @param session The session that records the code as its last failure.
/// @param diagnostics The port that receives the warning.
/// @return The refusal of a carrier without a service table.
std::unexpected<TunerError> refuse_unnamed(TsduckSession& session, application::Diagnostics& diagnostics)
{
    session.note_failure(application::NoServiceTable::code);
    application::NoServiceTable().warn(diagnostics, session.received());
    return std::unexpected(TunerError::no_service_table);
}

} // namespace

TsduckTuner::TsduckTuner(std::string device, std::chrono::milliseconds lock_wait, std::shared_ptr<const TsduckPlatform> platform,
    std::shared_ptr<application::Diagnostics> diagnostics)
    : platform_(std::move(platform)), diagnostics_(diagnostics ? std::move(diagnostics) : throw std::invalid_argument("diagnostics")),
      session_(platform_ ? std::make_unique<TsduckSession>(std::move(device), lock_wait, *platform_) : throw std::invalid_argument("platform"))
{
}

TsduckTuner::~TsduckTuner() = default;

std::expected<void, TunerError> TsduckTuner::tune(const domain::Multiplex& multiplex, application::ScanSignalObserver* observer)
{
    actual_.reset();
    discoveries_.clear();
    scanned_.reset();
    programmes_.reset();
    auto scanned = session_->scan(multiplex, observer);
    if (!scanned) {
        if (scanned.error() == TunerError::no_service_table) { return refuse_unnamed(*session_, *diagnostics_); }
        if (const auto received = session_->received(); received.bytes != 0) {
            diagnostics_->info("tsduck.scan", "The scan of a carrier read {} bytes, {} packets flagged as errors, and ended on {}.", received.bytes,
                received.flagged_packets, code_of(scanned.error()));
        }
        say_refusal(scanned.error());
        return std::unexpected(scanned.error());
    }
    scanned_ = std::move(scanned->scanner);
    programmes_ = std::move(scanned->programmes);
    CarrierWireWriter writer;
    return take_carrier(multiplex.accept(writer));
}

void TsduckTuner::say_refusal(TunerError reason) const noexcept
{
    // A known cause is routine on an empty carrier.
    // An unknown one is the one a person must read.
    const auto level = application::is_fault(reason) ? application::DiagnosticLevel::error : application::DiagnosticLevel::debug;
    const auto& said = session_->last_failure();
    if (said.empty()) { diagnostics_->say(level, "tsduck.tune_refused", "TSDuck refused a carrier: {}.", code_of(reason)); }
    else { diagnostics_->say(level, "tsduck.tune_refused", "TSDuck refused a carrier: {}: {}.", code_of(reason), said); }
}

std::expected<void, TunerError> TsduckTuner::take_carrier(const qvn_native_carrier& wire)
{
    auto carrier = carrier_from_wire(wire);
    if (!carrier) {
        diagnostics_->error("tsduck.carrier_refused", "A carrier cannot be read from its fields: {}.", code_of(carrier.error()));
        return std::unexpected(TunerError::failed);
    }
    actual_ = std::move(*carrier);
    return {};
}

std::expected<std::vector<application::ScannedService>, TunerError> TsduckTuner::read_services()
{
    if (!actual_ || !scanned_) { return std::unexpected(TunerError::failed); }
    discoveries_.clear();
    const auto& scanner = *scanned_;
    CarrierWireWriter writer;
    auto wire = actual_->accept(writer);
    ts::ModulationArgs observed;
    scanner.getTunerParameters(observed);
    if (wire.delivery == QVN_NATIVE_TERRESTRIAL && wire.plp == -1) {
        if (observed.delivery_system == ts::DS_DVB_T2) { wire.second_generation = adapters::second_generation; }
        else if (observed.delivery_system == ts::DS_DVB_T) { wire.second_generation = adapters::first_generation; }
    }
    auto announced = NitCarrierReader().read(session_->duck(), scanner, *actual_);
    discoveries_ = std::move(announced.carriers);
    if (wire.delivery == QVN_NATIVE_TERRESTRIAL && announced.current_t2) { wire.second_generation = adapters::second_generation; }
    if (const auto taken = take_carrier(wire); !taken) { return std::unexpected(taken.error()); }
    const auto selected = wire.plp == -1 ? std::nullopt : std::optional(domain::Plp::from(wire.plp).value());
    if (const auto verified = verify_pipe(selected, announced, session_->pipe_confirmation()); !verified) {
        return std::unexpected(verified.error());
    }

    ts::ServiceList listed;
    if (!scanner.getServices(listed)) {
        return std::unexpected(session_->last_failure().empty() ? TunerError::no_signal : session_->failure_reason());
    }

    const auto sdt = service_table_of(scanner);
    if (!sdt) { return refuse_unnamed(*session_, *diagnostics_); }
    // Maps that had not arrived leave their streams unknown.
    const auto described = ServiceDetailsReader().read(session_->duck(), sdt->get(), programmes_.get());
    const auto channels = channel_numbers_of(scanner);

    std::vector<application::ScannedService> services;
    for (const ts::Service& each : listed) {
        services.push_back(application::ScannedService{each.getONId(), each.getTSId(), domain::ServiceId(each.getId()),
            lcn_of(each, channels), each.getName().toUTF8()});
        if (const auto details = described.find(each.getId()); details != described.end()) {
            services.back().details = details->second;
        }
    }
    return services;
}

const std::string& TsduckTuner::last_failure() const noexcept
{
    return session_->last_failure();
}

} // namespace qvn::adapters
