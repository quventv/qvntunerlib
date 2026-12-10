#include "delivery/hdhomerun_documents.hpp"

#include <algorithm>
#include <format>
#include <limits>

#include "delivery/json_text.hpp"
#include "delivery/service_documents.hpp"

namespace qvn::delivery {

std::string HdHomeRunDocuments::discover(const DeviceIdentity& device) const
{
    return std::format(
        "{{\"FriendlyName\":{},\"ModelNumber\":\"QVNTUNER\",\"FirmwareName\":\"qvntuner\",\"FirmwareVersion\":{},\"DeviceID\":{},"
        "\"TunerCount\":{},\"BaseURL\":{},\"LineupURL\":{}}}",
        JsonText().quoted(device.friendly_name), JsonText().quoted(QVN_VERSION), JsonText().quoted(device.device_id), device.tuner_count,
        JsonText().quoted(device.base_url),
        JsonText().quoted(device.base_url + "/lineup.json"));
}

std::string HdHomeRunDocuments::lineup(const DeviceIdentity& device, std::span<const application::NumberedService> services) const
{
    std::string document = "[";
    for (const application::NumberedService& given : services) {
        const application::ScannedService& service = given.service;
        const std::string name = service.name.empty()
            ? std::format("{}.{}.{}", service.original_network, service.transport_stream, service.service.value())
            : service.name;
        if (document.size() > 1) {
            document += ',';
        }
        document += std::format("{{\"GuideNumber\":\"{}\",\"GuideName\":{}", given.number, JsonText().quoted(name));
        for (const auto& member : ServiceDocuments().hdhomerun(service.details)) { document += ',' + member; }
        document += std::format(",\"URL\":{}}}", JsonText().quoted(std::format("{}/auto/v{}", device.base_url, given.number)));
    }
    document += ']';
    return document;
}

std::string HdHomeRunDocuments::lineup_status(const application::ScanStatus& scan) const
{
    if (!scan.running) {
        return R"({"ScanInProgress":0,"ScanPossible":1,"Source":"Antenna","SourceList":["Antenna"]})";
    }
    const std::size_t asked = (std::min)(scan.asked, scan.total);
    // Past this count, a hundredfold product overflows.
    constexpr std::size_t widest = std::numeric_limits<std::size_t>::max() / 100;
    const std::size_t progress = scan.total == 0 ? 0 : asked > widest ? asked / (scan.total / 100) : asked * 100 / scan.total;
    return std::format(R"({{"ScanInProgress":1,"Progress":{},"Found":{}}})", std::min<std::size_t>(progress, 100), scan.services);
}

} // namespace qvn::delivery
