#include "adapters/tsduck/service_details_reader.hpp"

#include <algorithm>
#include <array>
#include <iterator>
#include <utility>
#include <vector>

#include "tsBinaryTable.h"
#include "tsPAT.h"

namespace qvn::adapters {

namespace {

using domain::ServiceKind;

/// @brief Maps a service type of EN 300 468 to what it broadcasts and whether it names high definition.
struct ServiceTypeRow {
    std::uint8_t type;
    ServiceKind kind;
    std::optional<bool> high_definition;
};

// Type 0x01 and 0x1F name no picture size, so they leave it open.
constexpr std::array service_types{
    ServiceTypeRow{0x01, ServiceKind::television, std::nullopt},
    ServiceTypeRow{0x02, ServiceKind::radio, std::nullopt},
    ServiceTypeRow{0x03, ServiceKind::data, std::nullopt},
    ServiceTypeRow{0x04, ServiceKind::television, std::nullopt},
    ServiceTypeRow{0x05, ServiceKind::television, std::nullopt},
    ServiceTypeRow{0x06, ServiceKind::television, std::nullopt},
    ServiceTypeRow{0x0A, ServiceKind::radio, std::nullopt},
    ServiceTypeRow{0x0B, ServiceKind::television, std::nullopt},
    ServiceTypeRow{0x0C, ServiceKind::data, std::nullopt},
    ServiceTypeRow{0x10, ServiceKind::data, std::nullopt},
    ServiceTypeRow{0x11, ServiceKind::television, true},
    ServiceTypeRow{0x16, ServiceKind::television, false},
    ServiceTypeRow{0x17, ServiceKind::television, false},
    ServiceTypeRow{0x18, ServiceKind::television, false},
    ServiceTypeRow{0x19, ServiceKind::television, true},
    ServiceTypeRow{0x1A, ServiceKind::television, true},
    ServiceTypeRow{0x1B, ServiceKind::television, true},
    ServiceTypeRow{0x1C, ServiceKind::television, true},
    ServiceTypeRow{0x1F, ServiceKind::television, std::nullopt},
};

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

void describe_service(domain::ServiceDetails& details, std::uint8_t type)
{
    if (type == 0) { return; }
    details.service_type = type;
    const auto row = std::ranges::find(service_types, type, &ServiceTypeRow::type);
    if (row == service_types.end()) { return; }
    details.kind = row->kind;
    details.high_definition = row->high_definition;
}

} // namespace

ServiceProgrammes::ServiceProgrammes(ts::DuckContext& duck) : duck_(duck), demux_(duck, this)
{
    demux_.addPID(ts::PID_PAT);
}

void ServiceProgrammes::feed(const ts::TSPacket& packet)
{
    demux_.feedPacket(packet);
}

bool ServiceProgrammes::complete() const noexcept
{
    return listed_ && std::ranges::all_of(*listed_, [this](std::uint16_t service) { return programmes_.contains(service); });
}

void ServiceProgrammes::handleTable(ts::SectionDemux&, const ts::BinaryTable& table)
{
    if (table.tableId() == ts::TID_PAT) {
        const ts::PAT pat(duck_, table);
        if (!pat.isValid()) { return; }
        std::set<std::uint16_t> services;
        for (const auto& [service, pid] : pat.pmts) {
            services.insert(service);
            const auto known = pids_.find(service);
            if (known != pids_.end() && known->second != pid) {
                programmes_.erase(service);
            }
            pids_[service] = pid;
            demux_.addPID(pid);
        }
        for (const auto& [service, pid] : pids_) {
            if (!services.contains(service)) { programmes_.erase(service); }
        }
        listed_ = std::move(services);
    } else if (table.tableId() == ts::TID_PMT) {
        auto map = std::make_shared<ts::PMT>(duck_, table);
        if (map->isValid()) { programmes_[map->service_id] = std::move(map); }
    }
}

std::map<std::uint16_t, domain::ServiceDetails> ServiceDetailsReader::read(ts::DuckContext& duck, const ts::SDT* sdt,
    const ServiceProgrammes* programmes) const
{
    std::map<std::uint16_t, domain::ServiceDetails> described;
    if (sdt && sdt->isValid()) {
        for (const auto& [id, entry] : sdt->services) {
            auto& details = described[id];
            describe_service(details, entry.serviceType(duck));
            details.provider = entry.providerName(duck).toUTF8();
            details.scrambled = entry.CA_controlled;
        }
    }
    if (!programmes) { return described; }
    for (const auto& [id, map] : programmes->programmes()) {
        auto& details = described[id];
        details.programme_read = true;
        bool access = streams_.announces_conditional_access(views_of(map->descs));
        for (const auto& [pid, stream] : map->streams) {
            const auto loop = views_of(stream.descs);
            auto reading = streams_.read({pid, stream.stream_type, loop});
            access = access || reading.conditional_access;
            details.skipped_descriptors = static_cast<std::uint16_t>(
                (std::min)(static_cast<unsigned>(details.skipped_descriptors) + reading.skipped, 0xFFFFu));
            std::ranges::move(reading.components, std::back_inserter(details.components));
        }
        if (access) { details.scrambled = true; }
    }
    return described;
}

} // namespace qvn::adapters
