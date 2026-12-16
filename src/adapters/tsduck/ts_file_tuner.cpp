#include "adapters/tsduck/ts_file_tuner.hpp"

#include <array>
#include <fstream>
#include <stdexcept>
#include <utility>

#include "adapters/tsduck/ts_service_reader.hpp"
#include "application/no_service_table.hpp"
#include "tsTSPacket.h"

namespace qvn::adapters {

TsFileTuner::TsFileTuner(std::filesystem::path recording, std::shared_ptr<application::Diagnostics> diagnostics)
    : recording_(std::move(recording)), diagnostics_(diagnostics ? std::move(diagnostics) : throw std::invalid_argument("diagnostics"))
{
}

std::expected<void, application::TunerError> TsFileTuner::tune(const domain::Multiplex&, application::ScanSignalObserver*)
{
    std::ifstream file(recording_, std::ios::binary);
    if (!file) {
        return std::unexpected(application::TunerError::gone);
    }
    std::array<char, ts::PKT_SIZE * 2> start{};
    file.read(start.data(), start.size());
    if (file.gcount() < static_cast<std::streamsize>(start.size()) || start[0] != ts::SYNC_BYTE || start[ts::PKT_SIZE] != ts::SYNC_BYTE) {
        return std::unexpected(application::TunerError::no_signal);
    }
    return {};
}

std::expected<std::vector<application::ScannedService>, application::TunerError> TsFileTuner::read_services()
{
    last_failure_.clear();
    std::ifstream file(recording_, std::ios::binary);
    if (!file) {
        return std::unexpected(application::TunerError::gone);
    }
    TsServiceReader reader;
    application::StreamCounters received;
    std::array<std::uint8_t, domain::transport_packet_size> packet{};
    std::size_t read = 0;
    for (; read < TsServiceReader::most_packets && !reader.complete(); ++read) {
        file.read(reinterpret_cast<char*>(packet.data()), static_cast<std::streamsize>(packet.size()));
        if (file.gcount() != static_cast<std::streamsize>(packet.size())) {
            break;
        }
        reader.feed(packet);
        received.feed(packet);
    }
    auto services = reader.services();
    // Packets came, yet none carried a service table.
    if (!services && read != 0) {
        last_failure_ = application::NoServiceTable::code;
        application::NoServiceTable().warn(*diagnostics_, received.counts());
        return std::unexpected(application::TunerError::no_service_table);
    }
    return services;
}

const std::string& TsFileTuner::last_failure() const noexcept
{
    return last_failure_;
}

} // namespace qvn::adapters
