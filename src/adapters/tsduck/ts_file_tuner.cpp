#include "adapters/tsduck/ts_file_tuner.hpp"

#include <array>
#include <fstream>
#include <utility>

#include "adapters/tsduck/ts_service_reader.hpp"
#include "tsTSPacket.h"

namespace qvn::adapters {

TsFileTuner::TsFileTuner(std::filesystem::path recording) : recording_(std::move(recording)) {}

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
    std::ifstream file(recording_, std::ios::binary);
    if (!file) {
        return std::unexpected(application::TunerError::gone);
    }
    TsServiceReader reader;
    std::array<std::uint8_t, domain::transport_packet_size> packet{};
    for (std::size_t read = 0; read < TsServiceReader::most_packets && !reader.complete(); ++read) {
        file.read(reinterpret_cast<char*>(packet.data()), static_cast<std::streamsize>(packet.size()));
        if (file.gcount() != static_cast<std::streamsize>(packet.size())) {
            break;
        }
        reader.feed(packet);
    }
    return reader.services();
}

} // namespace qvn::adapters
