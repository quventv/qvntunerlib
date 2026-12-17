#include <atomic>
#include <cstddef>
#include <expected>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <httplib.h>
#include <nlohmann/json.hpp>

#include "../support/eventually.hpp"
#include "../support/precondition_trap.hpp"
#include "../support/recording_diagnostics.hpp"
#include "application/device_passport_documents.hpp"
#include "application/silent_diagnostics.hpp"
#include "application/unavailable_device_probe.hpp"
#include "delivery/device_routes.hpp"
#include "device_passport_fixtures.hpp"
#include "native_api_doubles.hpp"
#include "served_routes.hpp"

using namespace qvn;
using application::TunerError;
using testing::Served;

namespace {

/// @brief Answers each probe from a script and records what it was asked.
class ScriptedProbe final : public application::DeviceCapabilityProbe {
public:
    /// @inheritdoc
    /// @exception std::runtime_error When `throws` is set.
    std::expected<application::DevicePassport, TunerError> probe(const application::TunerDevice& device, std::size_t ordinal) const override
    {
        ++calls;
        ++inside;
        released.wait(false);
        last_ordinal = ordinal;
        last_name = device.name;
        if (throws) { throw std::runtime_error("fixture probe failure"); }
        return result;
    }

    /// @brief The answer every probe gives.
    std::expected<application::DevicePassport, TunerError> result = testing::full_passport();
    /// @brief Makes the probes throw.
    bool throws = false;
    /// @brief How many probes were asked.
    mutable std::atomic<int> calls{0};
    /// @brief How many probes entered the call.
    mutable std::atomic<int> inside{0};
    /// @brief Whether the probes may go on; they wait while it is false.
    std::atomic<bool> released{true};
    /// @brief The ordinal the last probe was asked for.
    mutable std::size_t last_ordinal = 99;
    /// @brief The name of the device the last probe was asked about.
    mutable std::string last_name;
};

/// @brief Joins the text of every line a port recorded.
/// @param diagnostics The port.
/// @return The text, a line for each message.
std::string text_of(const qvn::testing::RecordingDiagnostics& diagnostics)
{
    std::string text;
    for (const auto& line : diagnostics.lines()) { text += line.message + "\n"; }
    return text;
}

/// @brief Holds a port that keeps its lines, and the inventory and the probe a group reads.
struct Rig {
    /// @brief Makes a rig of two devices.
    Rig()
    {
        devices.present = {{"/dev/dvb/adapter0/frontend0", "", {"DVB-T"}}, {"/dev/dvb/adapter1/frontend0", "", {"DVB-C"}}};
    }

    /// @brief Keeps the lines the routes write.
    std::shared_ptr<qvn::testing::RecordingDiagnostics> diagnostics = std::make_shared<qvn::testing::RecordingDiagnostics>();
    /// @brief The inventory.
    testing::SettableDevices devices;
    /// @brief The probe.
    ScriptedProbe probe;
    /// @brief The routes under test.
    delivery::DeviceRoutes routes{devices, probe, diagnostics};
};

} // namespace

TEST_CASE("A passport is served for the device at the position the inventory gives it", "[delivery][devices][passport]")
{
    Rig rig;
    Served served(rig.routes);

    const auto answer = served.get("/api/v1/devices/1/capabilities");

    REQUIRE(answer);
    CHECK(answer->status == 200);
    CHECK(answer->get_header_value("Content-Type") == "application/json");
    CHECK(answer->body == application::DevicePassportDocuments().describe(testing::full_passport(), QVN_VERSION));
    CHECK(rig.probe.calls == 1);
    CHECK(rig.probe.last_ordinal == 1);
    CHECK(rig.probe.last_name == "/dev/dvb/adapter1/frontend0");
}

TEST_CASE("A position past the inventory is unknown and the probe is not asked", "[delivery][devices][passport]")
{
    Rig rig;
    Served served(rig.routes);

    CHECK(served.get("/api/v1/devices/1/capabilities")->status == 200);
    const auto past = served.get("/api/v1/devices/2/capabilities");
    const auto beyond = served.get("/api/v1/devices/9999/capabilities");

    REQUIRE(past);
    CHECK(past->status == 404);
    CHECK(past->body == R"({"code":"device.unknown"})");
    REQUIRE(beyond);
    CHECK(beyond->status == 404);
    CHECK(rig.probe.calls == 1);
}

TEST_CASE("A path that is not a position is not served and the probe is not asked", "[delivery][devices][passport]")
{
    Rig rig;
    Served served(rig.routes);
    const auto path = GENERATE(as<std::string>{}, "/api/v1/devices/abc/capabilities", "/api/v1/devices//capabilities",
        "/api/v1/devices/12345/capabilities", "/api/v1/devices/-1/capabilities", "/api/v1/devices/1/capabilities/",
        "/api/v1/devices/1/capability", "/api/v1/devices/0x1/capabilities", "/api/v1/devices/1 /capabilities");
    INFO(path);

    const auto answer = served.get(path);

    REQUIRE(answer);
    CHECK(answer->status == 404);
    CHECK(rig.probe.calls == 0);
}

TEST_CASE("A failed inventory is a service refusal with the tuner code and the probe is not asked", "[delivery][devices][passport]")
{
    Rig rig;
    rig.devices.failure = TunerError::busy;
    Served served(rig.routes);

    const auto answer = served.get("/api/v1/devices/0/capabilities");

    REQUIRE(answer);
    CHECK(answer->status == 503);
    CHECK(answer->body == R"({"code":"tuner.busy"})");
    CHECK(rig.probe.calls == 0);
    CHECK(text_of(*rig.diagnostics).find("inventory tuner.busy") != std::string::npos);
}

TEST_CASE("An inventory that throws is a failure of the tuner and is logged as an error", "[delivery][devices][passport]")
{
    Rig rig;
    rig.devices.throws = true;
    Served served(rig.routes);

    const auto answer = served.get("/api/v1/devices/0/capabilities");

    REQUIRE(answer);
    CHECK(answer->status == 503);
    CHECK(answer->body == R"({"code":"tuner.failed"})");
    CHECK(rig.probe.calls == 0);
    CHECK(rig.diagnostics->count(application::DiagnosticLevel::error) == 1U);
    CHECK(text_of(*rig.diagnostics).find("fixture inventory failure") != std::string::npos);
}

TEST_CASE("A probe that fails is a service refusal with the tuner code", "[delivery][devices][passport]")
{
    Rig rig;
    rig.probe.result = std::unexpected(TunerError::gone);
    Served served(rig.routes);

    const auto answer = served.get("/api/v1/devices/0/capabilities");

    REQUIRE(answer);
    CHECK(answer->status == 503);
    CHECK(answer->body == R"({"code":"tuner.gone"})");
    CHECK(rig.diagnostics->count(application::DiagnosticLevel::warning) == 1U);
}

TEST_CASE("A platform with no passport answers the refusal of its probe on every device", "[delivery][devices][passport]")
{
    testing::SettableDevices devices;
    devices.present = {{"/dev/dvb/adapter0/frontend0", "", {"DVB-T"}}, {"/dev/dvb/adapter1/frontend0", "", {"DVB-C"}}};
    const application::UnavailableDeviceProbe probe;
    delivery::DeviceRoutes routes(devices, probe, std::make_shared<application::SilentDiagnostics>());
    Served served(routes);

    for (const auto* path : {"/api/v1/devices/0/capabilities", "/api/v1/devices/1/capabilities"}) {
        const auto answer = served.get(path);
        REQUIRE(answer);
        CHECK(answer->status == 503);
        CHECK(answer->body == R"({"code":"tuner.failed"})");
    }
    const auto unknown = served.get("/api/v1/devices/2/capabilities");
    REQUIRE(unknown);
    CHECK(unknown->status == 404);
}

TEST_CASE("The refusals of the shared cases are what a platform with no passport and a reader that could not start answer", "[delivery][devices][passport][contract]")
{
    std::ifstream file(QVN_CONTRACT_DIR "/devicePassportCases.json");
    const auto refusals = nlohmann::json::parse(file).at("refusals");
    REQUIRE(refusals.size() == 2U);
    testing::SettableDevices devices;
    devices.present = {{"/dev/dvb/adapter0/frontend0", "", {"DVB-T"}}};
    const application::UnsupportedDeviceProbe unsupported;
    const application::UnavailableDeviceProbe failed;
    const std::vector<const application::DeviceCapabilityProbe*> probes{&unsupported, &failed};

    for (std::size_t at = 0; at < probes.size(); ++at) {
        delivery::DeviceRoutes routes(devices, *probes[at], std::make_shared<application::SilentDiagnostics>());
        Served served(routes);
        const auto answer = served.get("/api/v1/devices/0/capabilities");
        REQUIRE(answer);
        CHECK(answer->status == refusals[at].at("status").get<int>());
        CHECK(answer->body == "{\"code\":\"" + refusals[at].at("code").get<std::string>() + "\"}");
    }
}

TEST_CASE("A platform with no passport answers 501 before it lists a device or takes a seat", "[delivery][devices][passport]")
{
    testing::SettableDevices devices;
    devices.throws = true;
    const application::UnsupportedDeviceProbe probe;
    delivery::DeviceRoutes routes(devices, probe, std::make_shared<application::SilentDiagnostics>(), 1);
    Served served(routes);

    const auto answer = served.get("/api/v1/devices/0/capabilities");
    const auto past = served.get("/api/v1/devices/9/capabilities");
    const auto not_a_position = served.get("/api/v1/devices/abc/capabilities");

    REQUIRE(answer);
    CHECK(answer->status == 501);
    REQUIRE(past);
    CHECK(past->status == 501);
    REQUIRE(not_a_position);
    CHECK(not_a_position->status == 404);
}

TEST_CASE("A probe that throws is a failure of the tuner and is logged as an error", "[delivery][devices][passport]")
{
    Rig rig;
    rig.probe.throws = true;
    Served served(rig.routes);

    const auto answer = served.get("/api/v1/devices/0/capabilities");

    REQUIRE(answer);
    CHECK(answer->status == 503);
    CHECK(answer->body == R"({"code":"tuner.failed"})");
    CHECK(rig.diagnostics->count(application::DiagnosticLevel::error) == 1U);
    CHECK(text_of(*rig.diagnostics).find("fixture probe failure") != std::string::npos);
}

TEST_CASE("The log names a tuner by its position and never by its device node", "[delivery][devices][passport]")
{
    Rig rig;
    Served served(rig.routes);

    static_cast<void>(served.get("/api/v1/devices/0/capabilities"));
    static_cast<void>(served.get("/api/v1/devices/7/capabilities"));
    rig.probe.result = std::unexpected(TunerError::busy);
    static_cast<void>(served.get("/api/v1/devices/1/capabilities"));

    const auto text = text_of(*rig.diagnostics);
    CHECK(text.find("tuner 0") != std::string::npos);
    CHECK(text.find("tuner 1") != std::string::npos);
    CHECK(text.find("adapter") == std::string::npos);
    CHECK(text.find("frontend") == std::string::npos);
}

TEST_CASE("The group is logged by one fixed route name", "[delivery][devices][passport]")
{
    Rig rig;
    httplib::Request request;

    request.path = "/api/v1/devices/3/capabilities";
    CHECK(rig.routes.log_route(request) == "/api/v1/devices/<n>/capabilities");
    request.path = "/api/v1/devices/3";
    CHECK_FALSE(rig.routes.log_route(request));
    request.path = "/api/v1/devices";
    CHECK_FALSE(rig.routes.log_route(request));
    request.path = "/api/v1/devices/x/capabilities";
    CHECK_FALSE(rig.routes.log_route(request));
}

TEST_CASE("A group needs a diagnostics port", "[delivery][devices][passport]")
{
    const qvn::testing::PreconditionTrap trap;
    testing::SettableDevices devices;
    ScriptedProbe probe;

    CHECK_THROWS_AS(delivery::DeviceRoutes(devices, probe, nullptr), qvn::testing::PreconditionViolation);
}

TEST_CASE("Probes in progress are limited and a request past the limit lists and probes nothing", "[delivery][devices][passport][limits]")
{
    Rig rig;
    delivery::DeviceRoutes limited(rig.devices, rig.probe, rig.diagnostics, 1);
    Served served(limited);
    rig.probe.released = false;
    int first_status = 0;
    std::thread probing([&] {
        const auto answer = served.get("/api/v1/devices/0/capabilities");
        first_status = answer ? answer->status : -1;
    });
    REQUIRE(testing::eventually([&] { return rig.probe.inside == 1; }));

    const auto refused = served.get("/api/v1/devices/1/capabilities");
    const auto unknown = served.get("/api/v1/devices/abc/capabilities");
    rig.probe.released = true;
    rig.probe.released.notify_all();
    probing.join();
    const auto later = served.get("/api/v1/devices/1/capabilities");

    REQUIRE(refused);
    CHECK(refused->status == 503);
    CHECK(refused->body == R"({"code":"device.busy"})");
    REQUIRE(unknown);
    CHECK(unknown->status == 404);
    CHECK(first_status == 200);
    REQUIRE(later);
    CHECK(later->status == 200);
    CHECK(rig.probe.inside == 2);
}