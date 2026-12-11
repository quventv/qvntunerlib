#include "cabi/passport_text.hpp"

#include "delivery/device_passport_documents.hpp"
#include "qvntuner/version.hpp"
#include "session/error_mapping.hpp"
#include "session/session_access.hpp"

namespace qvn::cabi {

std::expected<std::string, qvntuner::Error> PassportText::of(const qvntuner::Session& session, std::size_t ordinal) const
{
    const auto held = qvntuner::SessionAccess().hold(session);
    if (!held) { return std::unexpected(qvntuner::Error::invalid_option); }
    const auto& roles = *held->roles;
    const session::ErrorMapping mapping;
    const auto located = roles.device_views.locate(ordinal);
    if (!located) { return std::unexpected(mapping.of(located.error())); }
    if (roles.probe == nullptr) { return std::unexpected(qvntuner::Error::passport_unavailable); }
    const auto read = roles.probe->probe(located->view.device, located->position);
    if (!read) { return std::unexpected(mapping.of(read.error())); }
    return delivery::DevicePassportDocuments().describe(*read, qvntuner::version(), located->view.status, located->view.device.link);
}

} // namespace qvn::cabi