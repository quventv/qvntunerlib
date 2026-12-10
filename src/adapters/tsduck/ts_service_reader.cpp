#include "adapters/tsduck/ts_service_reader.hpp"

#include <algorithm>
#include <map>
#include <memory>
#include <optional>
#include <tuple>
#include <utility>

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

constexpr ts::PID network_pid = 0x0010;
constexpr ts::PID description_pid = 0x0011;
constexpr std::uint8_t channel_number_tag = 0x83;

static_assert(domain::transport_packet_size == ts::PKT_SIZE);

} // namespace

/// @brief Collects service tables and network channel numbers.
class TsServiceReader::Tables final : private ts::TableHandlerInterface {
public:
    Tables() : demux_(duck_, this), programmes_(duck_)
    {
        demux_.addPID(network_pid);
        demux_.addPID(description_pid);
    }

    void feed(const ts::TSPacket& packet)
    {
        demux_.feedPacket(packet);
        programmes_.feed(packet);
    }

    [[nodiscard]] bool complete() const noexcept { return described_.has_value() && numbered_ && programmes_.complete(); }

    [[nodiscard]] std::optional<std::vector<application::ScannedService>> services()
    {
        if (!described_) {
            return std::nullopt;
        }
        std::vector<application::ScannedService> listed = *described_;
        const auto details = ServiceDetailsReader().read(duck_, sdt_.get(), &programmes_);
        for (application::ScannedService& each : listed) {
            const auto number = numbers_.find({each.original_network, each.transport_stream, each.service.value()});
            if (number != numbers_.end()) {
                if (const auto lcn = domain::Lcn::from(number->second)) {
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
    void handleTable(ts::SectionDemux&, const ts::BinaryTable& table) override
    {
        if (table.tableId() == ts::TID_SDT_ACT) {
            describe(std::make_shared<const ts::SDT>(duck_, table));
        } else if (table.tableId() == ts::TID_NIT_ACT) {
            number(ts::NIT(duck_, table));
        }
    }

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

    void number(const ts::NIT& table)
    {
        if (!table.isValid()) {
            return;
        }
        for (const auto& [stream, transport] : table.transports) {
            for (std::size_t at = 0; at < transport.descs.count(); ++at) {
                const ts::Descriptor& descriptor = transport.descs[at];
                if (descriptor.tag() != channel_number_tag) {
                    continue;
                }
                const std::uint8_t* const body = descriptor.payload();
                for (std::size_t entry = 0; entry + 4 <= descriptor.payloadSize(); entry += 4) {
                    const auto service = static_cast<std::uint16_t>((body[entry] << 8) | body[entry + 1]);
                    numbers_[{stream.original_network_id, stream.transport_stream_id, service}] = ((body[entry + 2] & 0x03) << 8) | body[entry + 3];
                }
            }
        }
        numbered_ = true;
    }

    ts::DuckContext duck_;
    ts::SectionDemux demux_;
    ServiceProgrammes programmes_;
    std::shared_ptr<const ts::SDT> sdt_;
    std::optional<std::vector<application::ScannedService>> described_;
    std::map<std::tuple<std::uint16_t, std::uint16_t, std::uint16_t>, int> numbers_;
    bool numbered_ = false;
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