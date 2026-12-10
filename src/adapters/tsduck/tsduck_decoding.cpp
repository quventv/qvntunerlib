#include "adapters/tsduck/tsduck_decoding.hpp"

#include "adapters/tsduck/ts_service_reader.hpp"
#include "adapters/tsduck/tsduck_event_reader.hpp"
#include "adapters/tsduck/tsduck_service_filter.hpp"

namespace qvn::adapters {

std::expected<std::shared_ptr<TsduckDecoding>, std::string> TsduckDecoding::open(std::shared_ptr<application::LogFailureReporter>, std::shared_ptr<spdlog::logger>)
{
    return std::shared_ptr<TsduckDecoding>(new TsduckDecoding());
}

std::unique_ptr<application::ServiceFilter> TsduckDecoding::filter(domain::ServiceId service) const
{
    return std::make_unique<TsduckServiceFilter>(service);
}

std::unique_ptr<application::EventReading> TsduckDecoding::events(const application::ReceptionParts& parts) const
{
    return std::make_unique<TsduckEventReader>(parts);
}

std::expected<std::vector<application::ScannedService>, application::TunerError>
TsduckDecoding::services(std::span<const std::uint8_t> packets) const
{
    return TsServiceReader().read(packets);
}

} // namespace qvn::adapters
