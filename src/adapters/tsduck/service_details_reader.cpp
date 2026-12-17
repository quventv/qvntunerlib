#include "adapters/tsduck/service_details_reader.hpp"

#include <algorithm>
#include <array>
#include <iterator>
#include <utility>
#include <vector>

#include "domain/service_types.hpp"
#include "tsBinaryTable.h"
#include "tsPAT.h"

namespace qvn::adapters {

namespace {

/// @brief Views the valid descriptors of a list.
/// @param list The list.
/// @return One view for each valid descriptor, borrowing the list.
std::vector<DescriptorView> views_of(const ts::DescriptorList& list)
{
    std::vector<DescriptorView> views;
    views.reserve(list.count());
    for (std::size_t at = 0; at < list.count(); ++at) {
        const ts::Descriptor& descriptor = list[at];
        if (descriptor.isValid()) { views.push_back({descriptor.tag(), {descriptor.payload(), descriptor.payloadSize()}}); }
    }
    return views;
}

/// @brief Gives a service its type, its kind and whether it is high definition.
/// @param details The details to fill.
/// @param type The service type of the SDT; zero says nothing.
void describe_service(domain::ServiceDetails& details, std::uint8_t type)
{
    if (type == 0) { return; }
    details.service_type = type;
    if (const auto meaning = domain::ServiceTypes().meaning_of(type)) {
        details.kind = meaning->kind;
        details.high_definition = meaning->high_definition;
    }
}

} // namespace

ServiceProgrammes::ServiceProgrammes(ts::DuckContext& duck) : diagnostics_(quiet_), duck_(duck), demux_(duck, this)
{
    demux_.addPID(ts::PID_PAT);
}

ServiceProgrammes::ServiceProgrammes(ts::DuckContext& duck, application::Diagnostics& diagnostics)
    : diagnostics_(diagnostics), duck_(duck), demux_(duck, this)
{
    demux_.addPID(ts::PID_PAT);
}

void ServiceProgrammes::feed(const ts::TSPacket& packet)
{
    demux_.feedPacket(packet);
    if (still_ < quiet_packets) { ++still_; }
}

bool ServiceProgrammes::complete() const noexcept
{
    return listed_ && (still_ >= quiet_packets || std::ranges::all_of(*listed_, [this](std::uint16_t service) { return programmes_.contains(service); }));
}

void ServiceProgrammes::handleTable(ts::SectionDemux&, const ts::BinaryTable& table)
{
    if (table.tableId() == ts::TID_PAT) { take_association(table); }
    else if (table.tableId() == ts::TID_PMT) { take_map(table); }
}

void ServiceProgrammes::take_association(const ts::BinaryTable& table)
{
    const ts::PAT pat(duck_, table);
    if (!pat.isValid()) {
        diagnostics_.trace("service.table", "A programme association table that was not valid was passed over.");
        return;
    }
    std::map<std::uint16_t, ts::PID> listed(pat.pmts.begin(), pat.pmts.end());
    std::set<ts::PID> wanted;
    for (const auto& [service, pid] : listed) { wanted.insert(pid); }
    for (const auto& [service, pid] : pids_) {
        const auto now = listed.find(service);
        if (now != listed.end() && now->second == pid) { continue; }
        programmes_.erase(service);
        if (!wanted.contains(pid)) { demux_.removePID(pid); }
    }
    for (const ts::PID pid : wanted) { demux_.addPID(pid); }
    std::set<std::uint16_t> services;
    for (const auto& [service, pid] : listed) { services.insert(service); }
    if (listed_ != services) { still_ = 0; }
    listed_ = std::move(services);
    pids_ = std::move(listed);
}

void ServiceProgrammes::take_map(const ts::BinaryTable& table)
{
    auto map = std::make_shared<ts::PMT>(duck_, table);
    if (!map->isValid()) {
        diagnostics_.trace("service.table", "A programme map that was not valid was passed over.");
        return;
    }
    if (!programmes_.contains(map->service_id)) { still_ = 0; }
    programmes_[map->service_id] = std::move(map);
}

std::map<std::uint16_t, domain::ServiceDetails> ServiceDetailsReader::read(ts::DuckContext& duck, const ts::SDT* sdt,
    const ServiceProgrammes* programmes) const
{
    std::map<std::uint16_t, domain::ServiceDetails> described;
    describe_from_services(duck, sdt, described);
    if (programmes) { describe_from_programmes(*programmes, described); }
    return described;
}

void ServiceDetailsReader::describe_from_services(ts::DuckContext& duck, const ts::SDT* sdt,
    std::map<std::uint16_t, domain::ServiceDetails>& described) const
{
    if (!sdt || !sdt->isValid()) { return; }
    for (const auto& [id, entry] : sdt->services) {
        auto& details = described[id];
        describe_service(details, entry.serviceType(duck));
        details.provider = entry.providerName(duck).toUTF8();
        details.scrambled = entry.CA_controlled;
    }
}

void ServiceDetailsReader::describe_from_programmes(const ServiceProgrammes& programmes,
    std::map<std::uint16_t, domain::ServiceDetails>& described) const
{
    for (const auto& [id, map] : programmes.programmes()) {
        auto& details = described[id];
        auto& components = details.components.emplace();
        bool access = streams_.announces_conditional_access(views_of(map->descs));
        std::size_t skipped = 0;
        std::size_t truncated = 0;
        for (const auto& [pid, stream] : map->streams) {
            const auto loop = views_of(stream.descs);
            auto reading = streams_.read({pid, stream.stream_type, loop});
            access = access || reading.conditional_access;
            skipped += reading.skipped;
            truncated += reading.truncated;
            std::ranges::move(reading.components, std::back_inserter(components));
        }
        if (access) { details.scrambled = true; }
        if (skipped != 0 || truncated != 0) {
            diagnostics_.debug("service.descriptors", "Service {} left out {} descriptor entries and met {} descriptors cut short.", id, skipped, truncated);
        }
    }
}

} // namespace qvn::adapters
