#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <httplib.h>

#include "fake_backend.hpp"
#include "precondition_trap.hpp"
#include "qvntuner/server.hpp"
#include "session/session_dependencies.hpp"
#if defined(QVN_HAS_SATIP_FRONTEND)
#include "adapters/satip/satip_frontend.hpp"
#endif

using namespace std::chrono_literals;
using namespace qvn;
using qvntuner::Error;
using qvntuner::Server;
using qvntuner::ServerOptions;

namespace {

/// @brief The token of the server of the cases.
constexpr const char* token = "0123456789abcdef";

/// @brief Makes options for a server on loopback ports of the system's choice.
/// @return The options.
ServerOptions loopback()
{
    ServerOptions options;
    options.port = 0;
    options.api_port = 0;
    options.token = token;
    return options;
}

/// @brief Makes a channel on a terrestrial carrier.
/// @param number The assigned number.
/// @return The channel.
application::Channel channel(std::uint32_t number)
{
    return application::Channel{application::NumberedService{application::ScannedService{1, 1, domain::ServiceId(7), std::nullopt, "Rete"}, number},
        std::make_shared<domain::TerrestrialMultiplex>(*domain::Frequency::from_hertz(546'000'000), 8'000'000, std::nullopt)};
}

/// @brief Makes the headers of an authorized request.
/// @return The headers.
httplib::Headers bearer()
{
    return {{"Authorization", std::string("Bearer ") + token}};
}

/// @brief Lends a session the SAT>IP frontends of the build, as the host does.
/// @param dependencies The dependencies of the session.
/// @return The dependencies, with the frontends where the build has them.
session::SessionDependencies with_satip_frontends(session::SessionDependencies dependencies)
{
#if defined(QVN_HAS_SATIP_FRONTEND)
    dependencies.satip_frontends = std::make_shared<const adapters::SatIpFrontends>();
#endif
    return dependencies;
}

} // namespace

TEST_CASE("A server over a session serves its health, its line-up and its devices on the ports it was given", "[server]")
{
    const auto state = std::make_shared<testing::FakeBackendState>();
    state->devices = {application::TunerDevice{"Tuner", "usb", {"DVB-T"}, std::nullopt, std::nullopt}};
    auto session = testing::session_from(testing::dependencies_for(state, {channel(5)}));

    auto server = Server::start(session, loopback());

    REQUIRE(server);
    CHECK(server->port() != 0);
    CHECK(server->api_port() != 0);
    CHECK(server->port() != server->api_port());
    httplib::Client api("127.0.0.1", server->api_port());
    const auto health = api.Get("/api/v1/health");
    REQUIRE(health);
    CHECK(health->status == 200);
    CHECK(health->body.find(R"("lineup":"restored")") != std::string::npos);
    const auto lineup = api.Get("/api/v1/lineup");
    REQUIRE(lineup);
    CHECK(lineup->body.find(R"("number":5)") != std::string::npos);
    const auto devices = api.Get("/api/v1/devices");
    REQUIRE(devices);
    CHECK(devices->body.find(R"("name":"Tuner")") != std::string::npos);
    httplib::Client hdhomerun("127.0.0.1", server->port());
    const auto discover = hdhomerun.Get("/discover.json");
    REQUIRE(discover);
    CHECK(discover->status == 200);
}

TEST_CASE("A server refuses what it cannot serve: a session that was moved from, a short token and one port for two frontends", "[server]")
{
    const auto state = std::make_shared<testing::FakeBackendState>();
    auto session = testing::session_from(testing::dependencies_for(state));
    auto taker = std::move(session);

    CHECK(Server::start(session, loopback()).error() == Error::invalid_option);

    auto short_token = loopback();
    short_token.token = "short";
    CHECK(Server::start(taker, short_token).error() == Error::invalid_option);
    auto same = loopback();
    same.port = 5300;
    same.api_port = 5300;
    CHECK(Server::start(taker, same).error() == Error::invalid_option);
}

TEST_CASE("A port that is taken refuses the second server and leaves the first one serving", "[server]")
{
    const auto state = std::make_shared<testing::FakeBackendState>();
    auto session = testing::session_from(with_satip_frontends(testing::dependencies_for(state)));
    auto first = Server::start(session, loopback());
    REQUIRE(first);
    auto second_options = loopback();
    second_options.api_port = first->api_port();

    const auto second = Server::start(session, second_options);

    REQUIRE_FALSE(second);
    CHECK(second.error() == Error::listen_failed);
    CHECK(httplib::Client("127.0.0.1", first->api_port()).Get("/api/v1/health"));
}

TEST_CASE("A server keeps serving the session it was made over when that session is moved", "[server]")
{
    const auto state = std::make_shared<testing::FakeBackendState>();
    auto session = testing::session_from(testing::dependencies_for(state, {channel(5)}));
    auto started = Server::start(session, loopback());
    REQUIRE(started);
    std::optional<Server> server(std::move(*started));

    auto moved = std::move(session);

    const auto lineup = httplib::Client("127.0.0.1", server->api_port()).Get("/api/v1/lineup");
    REQUIRE(lineup);
    CHECK(lineup->body.find(R"("number":5)") != std::string::npos);
    CHECK(moved.channels().size() == 1);
    // The session outlives the server it serves.
    server.reset();
}

TEST_CASE("A scan of a named plan is started over HTTP through the session, and refused for a plan the table lacks", "[server]")
{
    const auto state = std::make_shared<testing::FakeBackendState>();
    auto session = testing::session_from(testing::dependencies_for(state));
    auto server = Server::start(session, loopback());
    REQUIRE(server);
    httplib::Client api("127.0.0.1", server->api_port());

    const auto refused = api.Post("/api/v1/scan", bearer(), R"({"plan":"mars"})", "application/json");
    const auto unauthorised = api.Post("/api/v1/scan", R"({"plan":"one"})", "application/json");
    const auto started = api.Post("/api/v1/scan", bearer(), R"({"plan":"one"})", "application/json");

    REQUIRE(refused);
    CHECK(refused->status == 404);
    CHECK(refused->body == R"({"code":"band_plan.unknown_plan"})");
    REQUIRE(unauthorised);
    CHECK(unauthorised->status == 401);
    REQUIRE(started);
    CHECK(started->status == 202);
    session.stop_scan();
}

TEST_CASE("The passport of a device is served where the session has a probe and is not a route where it has none", "[server]")
{
    const auto state = std::make_shared<testing::FakeBackendState>();
    state->devices = {application::TunerDevice{"Tuner", "usb", {"DVB-T"}, std::nullopt, std::nullopt}};
    auto without = testing::session_from(testing::dependencies_for(state));
    auto with_dependencies = testing::dependencies_for(state);
    with_dependencies.probe = std::make_unique<testing::EchoProbe>();
    auto with = testing::session_from(std::move(with_dependencies));
    auto plain = Server::start(without, loopback());
    auto probed = Server::start(with, loopback());
    REQUIRE(plain);
    REQUIRE(probed);

    const auto absent = httplib::Client("127.0.0.1", plain->api_port()).Get("/api/v1/devices/0/capabilities");
    const auto present = httplib::Client("127.0.0.1", probed->api_port()).Get("/api/v1/devices/0/capabilities");

    REQUIRE(absent);
    CHECK(absent->status == 404);
    REQUIRE(present);
    CHECK(present->status == 200);
    CHECK(present->body.find(R"("schema":1)") != std::string::npos);
}

TEST_CASE("Discovery listens on the address of its options and the server writes the ports it serves", "[server]")
{
    using qvn::application::DiagnosticLevel;
    const auto state = std::make_shared<testing::FakeBackendState>();
    auto session = testing::session_from(with_satip_frontends(testing::dependencies_for(state)));
    auto options = loopback();
    options.discovery = qvntuner::DiscoveryOptions{"127.0.0.1"};

    {
        auto started = Server::start(session, options);
        REQUIRE(started);
        CHECK(state->diagnostics->count(DiagnosticLevel::info, "server.native") == 1);
        CHECK(state->diagnostics->count(DiagnosticLevel::info, "server.hdhomerun") == 1);
    }

    CHECK(state->diagnostics->count(DiagnosticLevel::info, "server.stopped") == 1);
}

TEST_CASE("A server that was moved from may only be destroyed or assigned to", "[server]")
{
    const testing::PreconditionTrap trap;
    const auto state = std::make_shared<testing::FakeBackendState>();
    auto session = testing::session_from(testing::dependencies_for(state));
    auto started = Server::start(session, loopback());
    REQUIRE(started);
    auto first = std::move(*started);
    auto second = std::move(first);

    // NOLINTNEXTLINE(bugprone-use-after-move) Justification: the case reads a moved-from object.
    CHECK_THROWS_AS(first.port(), testing::PreconditionViolation);
    CHECK_THROWS_AS(first.api_port(), testing::PreconditionViolation);
    CHECK(second.port() != 0);
}

TEST_CASE("A backend with more tuners than a discovery answer can name is refused", "[server]")
{
    const auto state = std::make_shared<testing::FakeBackendState>();
    auto session = testing::session_from(testing::dependencies_for(state, {}, 256));

    CHECK(Server::start(session, loopback()).error() == Error::invalid_option);

    auto fewer = testing::session_from(testing::dependencies_for(state, {}, 255));
    CHECK(Server::start(fewer, loopback()));
}

TEST_CASE("A role that throws while the frontends are made is a frontend that cannot listen", "[server]")
{
    const auto fault = GENERATE(testing::Fault::runtime, testing::Fault::invalid);
    const auto state = std::make_shared<testing::FakeBackendState>();
    auto session = testing::session_from(testing::dependencies_for(state));
    state->tuners_fault = fault;

    const auto started = Server::start(session, loopback());

    REQUIRE_FALSE(started);
    CHECK(started.error() == Error::listen_failed);
    state->tuners_fault = testing::Fault::none;
    CHECK(Server::start(session, loopback()));
}

TEST_CASE("A server keeps serving after the session it was made over is destroyed", "[server]")
{
    const auto state = std::make_shared<testing::FakeBackendState>();
    auto session = std::make_unique<qvntuner::Session>(testing::session_from(testing::dependencies_for(state, {channel(5)})));
    auto server = Server::start(*session, loopback());
    REQUIRE(server);

    session.reset();

    const auto lineup = httplib::Client("127.0.0.1", server->api_port()).Get("/api/v1/lineup");
    REQUIRE(lineup);
    CHECK(lineup->body.find(R"("number":5)") != std::string::npos);
}

TEST_CASE("The SAT>IP frontend is served on the ports it was given and says when discovery is off", "[server][satip]")
{
#if !defined(QVN_HAS_SATIP_FRONTEND)
    SKIP("This build has no SAT>IP frontend.");
#endif
    using qvn::application::DiagnosticLevel;
    const auto state = std::make_shared<testing::FakeBackendState>();
    auto session = testing::session_from(with_satip_frontends(testing::dependencies_for(state)));
    auto options = loopback();
    options.satip = qvntuner::SatIpOptions{0, 0};
    options.discovery = qvntuner::DiscoveryOptions{"127.0.0.1"};

    const auto started = Server::start(session, options);

    REQUIRE(started);
    CHECK(state->diagnostics->count(DiagnosticLevel::warning, "server.satip") == 1);
}

TEST_CASE("A SAT>IP port that is taken refuses the server, the RTSP port and the description port alike", "[server][satip]")
{
#if !defined(QVN_HAS_SATIP_FRONTEND)
    SKIP("This build has no SAT>IP frontend.");
#endif
    const auto state = std::make_shared<testing::FakeBackendState>();
    auto session = testing::session_from(with_satip_frontends(testing::dependencies_for(state)));
    auto first = Server::start(session, loopback());
    REQUIRE(first);
    auto rtsp_taken = loopback();
    rtsp_taken.satip = qvntuner::SatIpOptions{first->api_port(), 0};
    auto description_taken = loopback();
    description_taken.satip = qvntuner::SatIpOptions{0, first->api_port()};

    const auto rtsp = Server::start(session, rtsp_taken);
    const auto description = Server::start(session, description_taken);

    REQUIRE_FALSE(rtsp);
    CHECK(rtsp.error() == Error::listen_failed);
    REQUIRE_FALSE(description);
    CHECK(description.error() == Error::listen_failed);
    CHECK(httplib::Client("127.0.0.1", first->api_port()).Get("/api/v1/health"));
}

TEST_CASE("A SAT>IP frontend over a plan with no terrestrial or cable carrier is an invalid option", "[server][satip]")
{
#if !defined(QVN_HAS_SATIP_FRONTEND)
    SKIP("This build has no SAT>IP frontend.");
#endif
    const auto state = std::make_shared<testing::FakeBackendState>();
    auto session = testing::session_from(with_satip_frontends(testing::dependencies_for(state, {}, 1, "usa atsc 57000000/6000000*3\n")));
    auto options = loopback();
    options.satip = qvntuner::SatIpOptions{0, 0};

    const auto started = Server::start(session, options);

    REQUIRE_FALSE(started);
    CHECK(started.error() == Error::invalid_option);
    CHECK(state->diagnostics->count(qvn::application::DiagnosticLevel::error, "server.satip") == 1);
}

TEST_CASE("A session opened without the SAT>IP frontend refuses a server that asks for it and serves one that does not", "[server][satip]")
{
    using qvn::application::DiagnosticLevel;
    const auto state = std::make_shared<testing::FakeBackendState>();
    auto session = testing::session_from(testing::dependencies_for(state));
    auto options = loopback();
    options.satip = qvntuner::SatIpOptions{0, 0};

    const auto refused = Server::start(session, options);
    const auto served = Server::start(session, loopback());

    REQUIRE_FALSE(refused);
    CHECK(refused.error() == Error::invalid_option);
    CHECK(state->diagnostics->count(DiagnosticLevel::error, "server.satip") == 1);
    REQUIRE(served);
    CHECK(httplib::Client("127.0.0.1", served->api_port()).Get("/api/v1/health"));
}

TEST_CASE("A taken HDHomeRun port refuses the server after the native interface was started and leaves the native port free", "[server]")
{
    const auto state = std::make_shared<testing::FakeBackendState>();
    auto session = testing::session_from(with_satip_frontends(testing::dependencies_for(state)));
    auto first = Server::start(session, loopback());
    REQUIRE(first);
    std::uint16_t spare = 0;
    {
        const auto probe = Server::start(session, loopback());
        REQUIRE(probe);
        spare = probe->api_port();
    }
    auto taken = loopback();
    taken.port = first->port();
    taken.api_port = spare;
    auto alone = loopback();
    alone.api_port = spare;

    const auto refused = Server::start(session, taken);

    REQUIRE_FALSE(refused);
    CHECK(refused.error() == Error::listen_failed);
    CHECK(Server::start(session, alone));
    CHECK(httplib::Client("127.0.0.1", first->port()).Get("/discover.json"));
}

TEST_CASE("Discovery that cannot open is a warning and leaves the server serving", "[server]")
{
    using qvn::application::DiagnosticLevel;
    const auto state = std::make_shared<testing::FakeBackendState>();
    auto session = testing::session_from(with_satip_frontends(testing::dependencies_for(state)));
    auto options = loopback();
    options.discovery = qvntuner::DiscoveryOptions{"not an address"};

    const auto started = Server::start(session, options);

    REQUIRE(started);
    CHECK(state->diagnostics->count(DiagnosticLevel::warning, "server.discovery") == 1);
    CHECK(httplib::Client("127.0.0.1", started->api_port()).Get("/api/v1/health"));
}

TEST_CASE("The discovery document of the HDHomeRun frontend carries the name, the identifier and the tuners of the options", "[server]")
{
    const auto state = std::make_shared<testing::FakeBackendState>();
    auto session = testing::session_from(testing::dependencies_for(state, {}, 2));
    auto options = loopback();
    options.name = "Salotto";
    options.device_id = 0x00ABCDEF;

    const auto started = Server::start(session, options);

    REQUIRE(started);
    const auto discover = httplib::Client("127.0.0.1", started->port()).Get("/discover.json");
    REQUIRE(discover);
    CHECK(discover->body.find(R"("FriendlyName":"Salotto")") != std::string::npos);
    CHECK(discover->body.find(R"("DeviceID":"00ABCDEF")") != std::string::npos);
    CHECK(discover->body.find(R"("TunerCount":2)") != std::string::npos);
}

TEST_CASE("A server assigned over another stops the frontends of the one it replaces", "[server]")
{
    const auto state = std::make_shared<testing::FakeBackendState>();
    auto session = testing::session_from(with_satip_frontends(testing::dependencies_for(state)));
    auto first = Server::start(session, loopback());
    auto second = Server::start(session, loopback());
    REQUIRE(first);
    REQUIRE(second);
    const auto replaced = first->api_port();
    REQUIRE(httplib::Client("127.0.0.1", replaced).Get("/api/v1/health"));

    *first = std::move(*second);

    CHECK_FALSE(httplib::Client("127.0.0.1", replaced).Get("/api/v1/health"));
    CHECK(httplib::Client("127.0.0.1", first->api_port()).Get("/api/v1/health"));
}
