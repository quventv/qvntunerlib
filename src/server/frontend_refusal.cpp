#include "server/frontend_refusal.hpp"

#include <expected>
#include <string_view>

#include "application/listener_lifecycle.hpp"

namespace qvntuner {

std::unexpected<Error> FrontendRefusal::of(qvn::application::Diagnostics& diagnostics, std::string_view frontend,
    qvn::delivery::FrontendError error) const
{
    diagnostics.error("server.listen", "The {} frontend could not be served: {}.", frontend, qvn::application::code_of(error));
    return std::unexpected(Error::listen_failed);
}

} // namespace qvntuner
