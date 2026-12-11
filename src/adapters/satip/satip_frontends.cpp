#include "adapters/satip/satip_frontend.hpp"

#include <memory>
#include <utility>

namespace qvn::adapters {

std::unique_ptr<application::ListenerLifecycle> SatIpFrontends::make(application::MultiplexStreams& streams, const application::SignalReadings& signal,
    std::shared_ptr<application::Diagnostics> diagnostics, application::SatIpFrontendOptions options) const
{
    return std::make_unique<SatIpFrontend>(streams, signal, std::move(diagnostics), options);
}

} // namespace qvn::adapters
