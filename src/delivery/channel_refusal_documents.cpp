#include "delivery/channel_refusal_documents.hpp"

#include <utility>

#include "delivery/json_reply.hpp"

namespace qvn::delivery {

namespace {

using application::ChannelOpenError;

/// @brief Gets the status a lease route answers a refusal with.
int lease_status(ChannelOpenError error) noexcept
{
    switch (error) {
    case ChannelOpenError::unknown_channel:
    case ChannelOpenError::lease_unknown: return httplib::StatusCode::NotFound_404;
    case ChannelOpenError::tuner_busy:
    case ChannelOpenError::cancelled:
    case ChannelOpenError::lease_channel_mismatch: return httplib::StatusCode::Conflict_409;
    case ChannelOpenError::recording_disabled: return httplib::StatusCode::Forbidden_403;
    case ChannelOpenError::no_signal:
    case ChannelOpenError::failed:
    case ChannelOpenError::plp_required:
    case ChannelOpenError::plp_unsupported:
    case ChannelOpenError::tuner_gone: return httplib::StatusCode::ServiceUnavailable_503;
    }
    std::unreachable();
}

/// @brief Gets the status the stream of a viewer answers a refusal with.
int viewer_status(ChannelOpenError error) noexcept
{
    switch (error) {
    case ChannelOpenError::unknown_channel: return httplib::StatusCode::NotFound_404;
    case ChannelOpenError::cancelled: return httplib::StatusCode::Conflict_409;
    case ChannelOpenError::tuner_busy:
    case ChannelOpenError::no_signal:
    case ChannelOpenError::failed:
    case ChannelOpenError::lease_unknown:
    case ChannelOpenError::lease_channel_mismatch:
    case ChannelOpenError::recording_disabled:
    case ChannelOpenError::plp_required:
    case ChannelOpenError::plp_unsupported:
    case ChannelOpenError::tuner_gone: return httplib::StatusCode::ServiceUnavailable_503;
    }
    std::unreachable();
}

} // namespace

int ChannelRefusalDocuments::status_of(ChannelOpenError error, application::Requester requester) const noexcept
{
    return requester == application::Requester::recording ? lease_status(error) : viewer_status(error);
}

void ChannelRefusalDocuments::write(ChannelOpenError error, application::Requester requester, httplib::Response& response) const
{
    JsonReply(response).refuse(status_of(error, requester), application::code_of(error));
}

} // namespace qvn::delivery
