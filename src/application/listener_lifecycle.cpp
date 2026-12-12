#include "application/listener_lifecycle.hpp"
#include "domain/contract.hpp"

#include <cstdint>
#include <expected>
#include <memory>
#include <string>
#include <utility>

namespace qvn::application {

ListenerLifecycle::ListenerLifecycle(std::shared_ptr<Diagnostics> diagnostics) : diagnostics_(std::move(diagnostics))
{
    QVN_EXPECTS(diagnostics_ != nullptr);
}

std::expected<std::uint16_t, FrontendError> ListenerLifecycle::start(const std::string& host, std::uint16_t port)
{
    if (started_) {
        diagnostics().warning("frontend.start_refused", "The {} frontend was asked to start while serving.", name());
        return std::unexpected(FrontendError::already_started);
    }
    auto bound = bind(host, port);
    if (!bound) {
        diagnostics().error("frontend.port_unavailable", "The {} frontend could not bind its requested port {}.", name(), port);
        return bound;
    }
    started_ = true;
    diagnostics().info("frontend.serving", "The {} frontend serves on port {}.", name(), *bound);
    return bound;
}

void ListenerLifecycle::stop()
{
    if (!started_) {
        return;
    }
    shutdown();
    started_ = false;
    diagnostics().info("frontend.stopped", "The {} frontend stopped.", name());
}

} // namespace qvn::application
