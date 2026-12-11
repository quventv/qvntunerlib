#include "application/silent_diagnostics.hpp"
#include "delivery/native_api_frontend.hpp"
#include "frontend_probe.hpp"
#include "frontend_roles.hpp"
#include "../delivery/memory_logos.hpp"

using namespace qvn::delivery;
using namespace qvn::delivery::testing;

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size)
{
    if (size > HttpDeliveryFrontend::largest_body + 8192) {
        return 0;
    }
    struct Rig {
        Guide guide;
        Lineup lineup;
        qvn::application::LogoArchive logos = qvn::testing::memory_logos();
        Scans scans;
        Recordings recordings;
        qvn::application::SignalBoard signal{1};
        Devices devices;
        NativeApiFrontend frontend{guide, lineup, logos, scans, recordings, std::string(token), signal, devices,
            std::make_shared<qvn::application::SilentDiagnostics>(), std::chrono::milliseconds::zero()};
        FrontendProbe probe{frontend};
    };
    static Rig rig;
    rig.probe.exercise({data, size});
    return 0;
}
