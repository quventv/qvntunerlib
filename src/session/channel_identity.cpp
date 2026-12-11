#include "qvntuner/channel_identity.hpp"

#include "application/service_identity_text.hpp"

namespace qvntuner {

std::expected<ChannelIdentity, Error> parse_channel_identity(std::string_view text) noexcept
{
    const auto read = qvn::application::ServiceIdentityText::from_text(text);
    if (!read) { return std::unexpected(Error::invalid_channel_identity); }
    return ChannelIdentity{read->original_network, read->transport_stream, read->service.value()};
}

std::string to_string(const ChannelIdentity& identity)
{
    return qvn::application::ServiceIdentityText::to_text(
        qvn::domain::ServiceIdentity{identity.original_network, identity.transport_stream, qvn::domain::ServiceId(identity.service)});
}

} // namespace qvntuner