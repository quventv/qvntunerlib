#include <atomic>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <httplib.h>
#include <spdlog/sinks/base_sink.h>
#include <spdlog/sinks/ostream_sink.h>
#include <sstream>
#include <stdexcept>
#include <thread>

#include "delivery/device_passport_documents.hpp"
#include "delivery/device_routes.hpp"
#include "device_passport_fixtures.hpp"
#include "native_api_doubles.hpp"

using namespace qvn;
using application::TunerError;

namespace {

/// @brief Answers each probe from a script and records what it was asked.
class ScriptedProbe final : public application::DeviceCapabilityProbe {
public:
    std::expected<application::DevicePassport, TunerError> probe(const application::TunerDevice& device, std::size_t ordinal) const override
    {
        ++calls;
        last_ordinal = ordinal;
        last_name = device.name;
        if (throws) { throw std::runtime_error("fixture probe failure"); }
        return result;
    }

    std::expected<application::DevicePassport, TunerError> result = testing::full_passport();
    bool throws = false;
    mutable std::atomic<int> calls{0};
    mutable std::size_t last_ordinal = 99;
    mutable std::string last_name;
};

/// @brief Serves a route group on a free local port for the length of a case.
class Served final {
public:
    explicit Served(delivery::RouteGroup& group)
    {
        group.mount(server_, delivery::BearerToken(""));
        port_ = server_.bind_to_any_port("127.0.0.1");
        worker_ = std::thread([this] { server_.listen_after_bind(); });
        server_.wait_until_ready();
    }

    ~Served()
    {
        server_.stop();
        worker_.join();
    }

    Served(const Served&) = delete;
    Served& operator=(const Served&) = delete;

    [[nodiscard]] httplib::Result get(const std::string& path) const { return httplib::Client("127.0.0.1", port_).Get(path); }

private:
    httplib::Server server_;
    std::thread worker_;
    int port_ = 0;
};

/// @brief Fails on every line it is given.
class ThrowingSink final : public spdlog::sinks::base_sink<std::mutex> {
protected:
    void sink_it_(const spdlog::details::log_msg&) override { throw std::runtime_error("fixture sink failure"); }
    void flush_() override {}
};

/// @brief Holds a logger that keeps its lines, and the inventory and the probe a group reads.
struct Rig {
    Rig()
    {
        logger->set_level(spdlog::level::trace);
        devices.present = {{"/dev/dvb/adapter0/frontend0", "", {"DVB-T"}}, {"/dev/dvb/adapter1/frontend0", "", {"DVB-C"}}};
    }

    std::ostringstream lines;
    std::shared_ptr<spdlog::logger> logger = std::make_shared<spdlog::logger>("devices", std::make_shared<spdlog::sinks::ostream_sink_mt>(lines));
    testing::SettableDevices devices;
    ScriptedProbe probe;
    delivery::DeviceRoutes routes{devices, probe, logger};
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
    CHECK(answer->body == delivery::DevicePassportDocuments().describe(testing::full_passport(), QVN_VERSION));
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
    CHECK(rig.lines.str().find("inventory tuner.busy") != std::string::npos);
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
    CHECK(rig.lines.str().find("[error]") != std::string::npos);
    CHECK(rig.lines.str().find("fixture inventory failure") != std::string::npos);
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
    CHECK(rig.lines.str().find("[warning]") != std::string::npos);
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
    CHECK(rig.lines.str().find("[error]") != std::string::npos);
    CHECK(rig.lines.str().find("fixture probe failure") != std::string::npos);
}

TEST_CASE("The log names a tuner by its position and never by its device node", "[delivery][devices][passport]")
{
    Rig rig;
    Served served(rig.routes);

    static_cast<void>(served.get("/api/v1/devices/0/capabilities"));
    static_cast<void>(served.get("/api/v1/devices/7/capabilities"));
    rig.probe.result = std::unexpected(TunerError::busy);
    static_cast<void>(served.get("/api/v1/devices/1/capabilities"));

    const auto text = rig.lines.str();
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

TEST_CASE("A group without a logger is refused", "[delivery][devices][passport]")
{
    testing::SettableDevices devices;
    ScriptedProbe probe;

    CHECK_THROWS_AS(delivery::DeviceRoutes(devices, probe, nullptr), std::invalid_argument);
}

TEST_CASE("A logger that throws does not change the answer of a route", "[delivery][devices][passport]")
{
    auto logger = std::make_shared<spdlog::logger>("throwing", std::make_shared<ThrowingSink>());
    logger->set_level(spdlog::level::trace);
    logger->set_error_handler([](const std::string&) { throw std::runtime_error("fixture log failure"); });
    testing::SettableDevices devices;
    devices.present = {{"/dev/dvb/adapter0/frontend0", "", {"DVB-T"}}};
    ScriptedProbe probe;
    delivery::DeviceRoutes routes(devices, probe, logger);
    Served served(routes);

    const auto served_passport = served.get("/api/v1/devices/0/capabilities");
    const auto past = served.get("/api/v1/devices/5/capabilities");
    probe.result = std::unexpected(TunerError::gone);
    const auto gone = served.get("/api/v1/devices/0/capabilities");
    devices.throws = true;
    const auto thrown = served.get("/api/v1/devices/0/capabilities");

    REQUIRE(served_passport);
    CHECK(served_passport->status == 200);
    REQUIRE(past);
    CHECK(past->status == 404);
    REQUIRE(gone);
    CHECK(gone->body == R"({"code":"tuner.gone"})");
    REQUIRE(thrown);
    CHECK(thrown->body == R"({"code":"tuner.failed"})");
}