#include <memory>

#include "application/silent_diagnostics.hpp"
#include "delivery/hdhomerun_frontend.hpp"
#include "frontend_probe.hpp"
#include "frontend_roles.hpp"

using namespace qvn::delivery;
using namespace qvn::delivery::testing;

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size)
{
    if (size > HttpDeliveryFrontend::largest_body + 8192) {
        return 0;
    }
    struct Rig {
        Lineup lineup;
        Viewers viewers;
        Recordings recordings;
        Scans scans;
        HdHomeRunFrontend frontend{DeviceIdentity{"10AB12CD", "Fake", "", 1}, lineup, viewers, recordings, scans,
            std::make_shared<qvn::application::SilentDiagnostics>()};
        FrontendProbe probe{frontend};
    };
    // A rig for each input, so a crash replays.
    const auto rig = std::make_unique<Rig>();
    static_cast<void>(rig->probe.exercise({data, size}));
    return 0;
}
