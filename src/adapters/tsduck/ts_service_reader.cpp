#include "adapters/tsduck/ts_service_reader.hpp"

#include <algorithm>
#include <array>
#include <map>
#include <memory>
#include <optional>
#include <tuple>
#include <utility>

#include "adapters/tsduck/channel_numbers.hpp"
#include "adapters/tsduck/service_details_reader.hpp"
#include "tsBinaryTable.h"
#include "tsDescriptor.h"
#include "tsDuckContext.h"
#include "tsNIT.h"
#include "tsSDT.h"
#include "tsSectionDemux.h"
#include "tsTSPacket.h"
#include "tsTableHandlerInterface.h"

namespace qvn::adapters {

namespace {

/// @brief The PID of the network information table.
constexpr ts::PID network_pid = 0x0010;
/// @brief The PID of the service description table.
constexpr ts::PID description_pid = 0x0011;

static_assert(domain::transport_packet_size == ts::PKT_SIZE);

} // namespace

/// @brief Collects service tables and network channel numbers.
class TsServiceReader::Tables final : private ts::TableHandlerInterface {
public:
    /// @brief Makes the collector, listening to the network and description PIDs.
    Tables() : demux_(duck_, this), programmes_(duck_)
    {
        demux_.addPID(network_pid);
        demux_.addPID(description_pid);
    }

    /// @brief Gives a packet to the demultiplexer and to the programme maps.
    /// @param packet The packet.
    void feed(const ts::TSPacket& packet)
    {
        demux_.feedPacket(packet);
        programmes_.feed(packet);
    }

    /// @brief Tells whether the description table, the channel numbers and the programme maps are in.
    /// @return True when they are.
    [[nodiscard]] bool complete() const noexcept { return described_.has_value() && channels_.seen() && programmes_.complete(); }

    /// @brief Gets the services with their channel numbers and descriptions.
    /// @return The services, or nothing while no description table was read.
    [[nodiscard]] std::optional<std::vector<application::ScannedService>> services()
    {
        if (!described_) {
            return std::nullopt;
        }
        std::vector<application::ScannedService> listed = *described_;
        const auto details = ServiceDetailsReader().read(duck_, sdt_.get(), &programmes_);
        for (application::ScannedService& each : listed) {
            if (const auto number = channels_.number_of(each.original_network, each.transport_stream, each.service.value())) {
                if (const auto lcn = domain::Lcn::from(*number)) {
                    each.lcn = *lcn;
                }
            }
            if (const auto described = details.find(each.service.value()); described != details.end()) {
                each.details = described->second;
            }
        }
        return listed;
    }

private:
    /// @inheritdoc
    void handleTable(ts::SectionDemux&, const ts::BinaryTable& table) override
    {
        if (table.tableId() == ts::TID_SDT_ACT) {
            describe(std::make_shared<const ts::SDT>(duck_, table));
        } else if (table.tableId() == ts::TID_NIT_ACT) {
            channels_.read(ts::NIT(duck_, table));
        }
    }

    /// @brief Takes the services a description table lists.
    /// @param table The table; an invalid one is passed over.
    void describe(std::shared_ptr<const ts::SDT> table)
    {
        if (!table->isValid()) {
            return;
        }
        std::vector<application::ScannedService> listed;
        for (const auto& [id, service] : table->services) {
            listed.push_back(application::ScannedService{table->onetw_id, table->ts_id, domain::ServiceId(id), std::nullopt,
                service.serviceName(duck_).toUTF8()});
        }
        described_ = std::move(listed);
        sdt_ = std::move(table);
    }

    ts::DuckContext duck_;
    ts::SectionDemux demux_;
    ServiceProgrammes programmes_;
    std::shared_ptr<const ts::SDT> sdt_;
    std::optional<std::vector<application::ScannedService>> described_;
    ChannelNumbers channels_;
};

TsServiceReader::TsServiceReader() : tables_(std::make_unique<Tables>()) {}

TsServiceReader::~TsServiceReader() = default;

void TsServiceReader::feed(std::span<const std::uint8_t, domain::transport_packet_size> packet)
{
    ts::TSPacket held;
    std::ranges::copy(packet, held.b);
    if (held.hasValidSync()) { tables_->feed(held); }
}

bool TsServiceReader::complete() const noexcept
{
    return tables_->complete();
}

std::expected<std::vector<application::ScannedService>, application::TunerError> TsServiceReader::services()
{
    auto listed = tables_->services();
    if (!listed) { return std::unexpected(application::TunerError::no_signal); }
    return std::move(*listed);
}

std::expected<std::vector<application::ScannedService>, application::TunerError> TsServiceReader::read(std::span<const std::uint8_t> packets)
{
    const auto count = std::min(most_packets, packets.size() / domain::transport_packet_size);
    for (std::size_t at = 0; at < count && !complete(); ++at) {
        feed(packets.subspan(at * domain::transport_packet_size).first<domain::transport_packet_size>());
    }
    return services();
}

} // namespace qvn::adapters