#include "delivery/recording_lease_documents.hpp"

#include <format>
#include <limits>
#include <nlohmann/json.hpp>

#include "delivery/channel_refusal_documents.hpp"
#include "delivery/json_text.hpp"

namespace qvn::delivery {

std::optional<std::uint32_t> RecordingLeaseDocuments::channel(std::string_view body) const
{
    using Json = nlohmann::json;
    unsigned keys = 0;
    const auto parsed = Json::parse(body, [&keys](int, Json::parse_event_t event, Json&) {
        if (event == Json::parse_event_t::key) {
            ++keys;
        }
        return true;
    }, false);
    if (!parsed.is_object() || keys != 1 || !parsed.contains("channel") || !parsed["channel"].is_number_unsigned()) {
        return std::nullopt;
    }
    const auto number = parsed["channel"].get<std::uint64_t>();
    if (number == 0 || number > std::numeric_limits<std::uint32_t>::max()) {
        return std::nullopt;
    }
    return static_cast<std::uint32_t>(number);
}

std::string RecordingLeaseDocuments::render(const application::RecordingLease& lease) const
{
    return std::format(R"({{"lease":{},"channel":{},"tuner":{}}})", JsonText().quoted(lease.id), lease.channel, lease.tuner);
}

void RecordingLeaseDocuments::refuse(application::ChannelOpenError error, httplib::Response& response) const
{
    ChannelRefusalDocuments().write(error, application::Requester::recording, response);
}

} // namespace qvn::delivery
