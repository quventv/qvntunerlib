#include <chrono>
#include <filesystem>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <spdlog/spdlog.h>

#include "adapters/usbhost/usbhost_session.hpp"
#include "adapters/usbhost/usbhost_backend.hpp"

using namespace qvn;
using namespace std::chrono_literals;

TEST_CASE("An USB bridge refuses an unsupported carrier without opening a socket")
{
    adapters::UsbHostSession bridge("not a socket", 0, 10ms);
    const auto frequency = *domain::Frequency::from_hertz(546'000'000);
    const auto width = bridge.start(domain::TerrestrialMultiplex(frequency, 9'000'000, std::nullopt));
    const auto cable = bridge.start(domain::CableMultiplex(frequency, 6'900'000));
    REQUIRE_FALSE(width);
    REQUIRE_FALSE(cable);
    CHECK(width.error() == application::TunerError::failed);
    CHECK(cable.error() == application::TunerError::failed);
}

TEST_CASE("A bridge that is not running is reported absent without waiting for it")
{
    const auto path = std::filesystem::temp_directory_path() / "qvn-no-bridge.sock";
    adapters::UsbHostSession bridge(path.string(), 0, 10ms);
    const auto asked = std::chrono::steady_clock::now();
    const auto inventory = bridge.device();
    const auto tuned = bridge.start(domain::TerrestrialMultiplex(*domain::Frequency::from_hertz(546'000'000), 8'000'000, std::nullopt));
    CHECK(std::chrono::steady_clock::now() - asked < 1s);
    REQUIRE(inventory);
    CHECK_FALSE(*inventory);
    REQUIRE_FALSE(tuned);
    CHECK(tuned.error() == application::TunerError::gone);
}

TEST_CASE("An absent bridge cannot be reported as a tuned USB device")
{
    adapters::UsbHostSession bridge(std::string(4096, 'x'), 0, 10ms);
    const auto inventory = bridge.device();
    REQUIRE(inventory);
    CHECK_FALSE(*inventory);
    const auto tuned = bridge.start(domain::TerrestrialMultiplex(*domain::Frequency::from_hertz(546'000'000), 8'000'000, std::nullopt));
    REQUIRE_FALSE(tuned);
    CHECK(tuned.error() == application::TunerError::gone);
}

#include <array>
#include <atomic>
#include <thread>
#include "fake_bridge.hpp"
#include "rejecting_log_sink.hpp"

namespace {

constexpr std::string_view greeting = "{\"ok\":true,\"protocol\":2,\"server\":\"qvnusbdvb\",\"extension\":true}\n";

class RejectingDiagnostics final {
public:
    RejectingDiagnostics() : previous_(spdlog::default_logger()), sink_(std::make_shared<testing::RejectingLogSink>())
    {
        auto logger = std::make_shared<spdlog::logger>("fixture", sink_);
        logger->set_level(spdlog::level::debug);
        logger->set_error_handler([](const std::string&) { throw std::runtime_error("Diagnostic delivery failed"); });
        spdlog::set_default_logger(std::move(logger));
    }
    ~RejectingDiagnostics() { spdlog::set_default_logger(std::move(previous_)); }
    [[nodiscard]] unsigned attempts() const noexcept { return sink_->attempts(); }
private:
    std::shared_ptr<spdlog::logger> previous_;
    std::shared_ptr<testing::RejectingLogSink> sink_;
};

}

TEST_CASE("The USB bridge version two sends a split packet without losing its boundaries")
{
    std::array<std::string, 4> commands;
    testing::FakeBridge peer;
    REQUIRE(peer.listening());
    peer.run([&](testing::FakeBridge& fake) {
        const auto control = fake.accept();
        commands[0] = fake.line(control);
        fake.send(control, greeting.substr(0, 15));
        fake.send(control, greeting.substr(15));
        commands[1] = fake.line(control);
        fake.send(control, "{\"id\":1,\"ok\":true}\n");
        commands[2] = fake.line(control);
        fake.send(control, "{\"event\":\"state\",\"state\":\"locked\"}\n{\"id\":2,\"ok\":true,\"state\":\"locked\"}\n");
        const auto stream = fake.accept();
        commands[3] = fake.line(stream);
        std::string packet(188, 'x');
        packet[0] = 0x47;
        fake.send(stream, std::string(greeting) + packet.substr(0, 82));
        std::this_thread::sleep_for(30ms);
        fake.send(stream, packet.substr(82) + packet);
        std::this_thread::sleep_for(50ms);
        fake.close(stream);
        fake.close(control);
    });
    adapters::UsbHostSession bridge(peer.path(), 0, 1s);
    const auto carrier = domain::TerrestrialMultiplex(*domain::Frequency::from_hertz(546'000'000), 8'000'000, *domain::Plp::from(7));
    REQUIRE(bridge.start(carrier));
    std::vector<std::uint8_t> data;
    const auto until = std::chrono::steady_clock::now() + 1s;
    while (data.size() < 376 && std::chrono::steady_clock::now() < until) {
        const auto batch = bridge.packets();
        data.insert(data.end(), batch.begin(), batch.end());
        std::this_thread::sleep_for(1ms);
    }
    REQUIRE(data.size() == 376);
    CHECK(data[0] == 0x47);
    CHECK(data[188] == 0x47);
    peer.join();
    CHECK(commands[0].find("\"protocol\":2") != std::string::npos);
    CHECK(commands[1].find("\"delivery_system\":\"DVBT2\"") != std::string::npos);
    CHECK(commands[1].find("\"plp\":7") != std::string::npos);
    CHECK(commands[2].find("\"command\":\"status\"") != std::string::npos);
    CHECK(commands[3].find("\"role\":\"stream\"") != std::string::npos);
    const auto lost = bridge.signal();
    REQUIRE_FALSE(lost);
    CHECK(lost.error() == application::TunerError::gone);
}

TEST_CASE("The USB bridge measures reach the reading in millidecibels and anything else stays unknown")
{
    testing::FakeBridge peer;
    REQUIRE(peer.listening());
    peer.run([&](testing::FakeBridge& fake) {
        const auto control = fake.accept();
        static_cast<void>(fake.line(control));
        fake.send(control, std::string(greeting));
        static_cast<void>(fake.line(control));
        fake.send(control, "{\"id\":1,\"ok\":true}\n");
        static_cast<void>(fake.line(control));
        fake.send(control, "{\"id\":2,\"ok\":true,\"state\":\"locked\"}\n");
        const auto stream = fake.accept();
        static_cast<void>(fake.line(stream));
        fake.send(stream, std::string(greeting));
        static_cast<void>(fake.line(control));
        fake.send(control, "{\"id\":3,\"ok\":true,\"state\":\"locked\",\"strength_mdbm\":-58000,\"cnr_mdb\":29750}\n");
        static_cast<void>(fake.line(control));
        fake.send(control, "{\"id\":4,\"ok\":true,\"state\":\"tuning\",\"strength_mdbm\":\"-58000\"}\n");
        static_cast<void>(fake.line(control));
        fake.close(stream);
        fake.close(control);
    });
    adapters::UsbHostSession bridge(peer.path(), 0, 1s);
    REQUIRE(bridge.start(domain::TerrestrialMultiplex(*domain::Frequency::from_hertz(658'000'000), 8'000'000, std::nullopt)));
    const auto stated = bridge.signal();
    REQUIRE(stated);
    REQUIRE(stated->strength);
    REQUIRE(stated->noise_ratio);
    CHECK(stated->strength->value == -58'000);
    CHECK(stated->strength->unit == application::SignalUnit::millidecibel);
    CHECK(stated->noise_ratio->value == 29'750);
    CHECK(stated->noise_ratio->unit == application::SignalUnit::millidecibel);
    const auto unknown = bridge.signal();
    REQUIRE(unknown);
    CHECK_FALSE(unknown->locked);
    CHECK_FALSE(unknown->strength);
    CHECK_FALSE(unknown->noise_ratio);
    bridge.stop();
    peer.join();
}

TEST_CASE("The USB bridge refuses the wrong protocol version even when diagnostics fail")
{
    const RejectingDiagnostics diagnostics;
    testing::FakeBridge peer;
    REQUIRE(peer.listening());
    peer.run([](testing::FakeBridge& fake) {
        const auto control = fake.accept();
        static_cast<void>(fake.line(control));
        fake.send(control, "{\"ok\":false,\"protocol\":1,\"error\":\"protocol.unsupported\"}\n");
        fake.close(control);
    });
    adapters::UsbHostSession bridge(peer.path(), 0, 10ms);
    const auto tuned = bridge.start(domain::TerrestrialMultiplex(*domain::Frequency::from_hertz(546'000'000), 8'000'000, std::nullopt));
    REQUIRE_FALSE(tuned);
    CHECK(tuned.error() == application::TunerError::failed);
    peer.join();
    CHECK(diagnostics.attempts() == 1);
}

TEST_CASE("A USB bridge stream closure ends reception for each documented reason even when diagnostics fail")
{
    const RejectingDiagnostics diagnostics;
    for (const std::string_view reason : {"client_left", "slow_consumer", "unexpected_data"}) {
        testing::FakeBridge peer;
        REQUIRE(peer.listening());
        peer.run([&](testing::FakeBridge& fake) {
            const auto control = fake.accept();
            static_cast<void>(fake.line(control));
            fake.send(control, greeting);
            static_cast<void>(fake.line(control));
            fake.send(control, "{\"id\":1,\"ok\":true}\n");
            static_cast<void>(fake.line(control));
            fake.send(control, "{\"id\":2,\"ok\":true,\"state\":\"locked\"}\n");
            const auto stream = fake.accept();
            static_cast<void>(fake.line(stream));
            fake.send(stream, greeting);
            fake.send(control, "{\"event\":\"stream.closed\",\"reason\":\"" + std::string(reason) + "\"}\n");
            static_cast<void>(fake.line(control));
            fake.send(control, "{\"id\":3,\"ok\":true,\"state\":\"locked\"}\n");
            fake.close(stream);
            fake.close(control);
        });
        adapters::UsbHostSession bridge(peer.path(), 0, 10ms);
        const auto carrier = domain::TerrestrialMultiplex(*domain::Frequency::from_hertz(546'000'000), 8'000'000, std::nullopt);
        REQUIRE(bridge.start(carrier));
        const auto lost = bridge.signal();
        REQUIRE_FALSE(lost);
        CHECK(lost.error() == application::TunerError::gone);
        peer.join();
    }
    CHECK(diagnostics.attempts() == 3);
}

TEST_CASE("A second-generation USB tune without a pipe does not inherit the previous pipe")
{
    std::array<std::string, 2> requests;
    testing::FakeBridge peer;
    REQUIRE(peer.listening());
    peer.run([&](testing::FakeBridge& fake) {
        for (std::size_t index = 0; index < requests.size(); ++index) {
            const auto control = fake.accept();
            static_cast<void>(fake.line(control));
            fake.send(control, greeting);
            requests[index] = fake.line(control);
            fake.send(control, "{\"id\":1,\"ok\":true}\n");
            static_cast<void>(fake.line(control));
            fake.send(control, "{\"id\":2,\"ok\":true,\"state\":\"locked\"}\n");
            const auto stream = fake.accept();
            static_cast<void>(fake.line(stream));
            fake.send(stream, greeting);
            static_cast<void>(fake.line(control));
            fake.close(stream);
            fake.close(control);
        }
    });
    adapters::UsbHostSession bridge(peer.path(), 0, 500ms);
    const auto frequency = *domain::Frequency::from_hertz(546'000'000);
    REQUIRE(bridge.start(domain::TerrestrialMultiplex(frequency, 8'000'000, *domain::Plp::from(7))));
    bridge.stop();
    REQUIRE(bridge.start(domain::TerrestrialMultiplex(frequency, 8'000'000, std::nullopt, domain::TerrestrialGeneration::second)));
    bridge.stop();
    peer.join();
    CHECK(requests[0].find("\"plp\":7") != std::string::npos);
    CHECK(requests[1].find("\"plp\"") == std::string::npos);
    CHECK(requests[1].find("\"delivery_system\":\"DVBT2\"") != std::string::npos);
}
TEST_CASE("USB inventory names the tuner with the systems it receives, also while another program uses it")
{
    testing::FakeBridge peer;
    REQUIRE(peer.listening());
    peer.run([](testing::FakeBridge& fake) {
        const auto control = fake.accept();
        static_cast<void>(fake.line(control));
        fake.send(control, std::string(greeting));
        static_cast<void>(fake.line(control));
        fake.send(control, "{\"id\":1,\"ok\":true,\"name\":\"Demodulator\",\"delivery_systems\":[\"DVBT\",\"ATSC\",7],\"state\":\"idle\"}\n");
        fake.close(control);
        const auto turned_away = fake.accept();
        static_cast<void>(fake.line(turned_away));
        fake.send(turned_away, "{\"ok\":false,\"protocol\":2,\"error\":\"control.busy\",\"name\":\"Demodulator\",\"delivery_systems\":[\"DVBT2\"]}\n");
        fake.close(turned_away);
        const auto anonymous = fake.accept();
        static_cast<void>(fake.line(anonymous));
        fake.send(anonymous, "{\"ok\":false,\"protocol\":2,\"error\":\"control.busy\"}\n");
        fake.close(anonymous);
    });
    adapters::UsbHostSession bridge(peer.path(), 0, 10ms);
    const auto idle = bridge.device();
    const auto busy = bridge.device();
    const auto unnamed = bridge.device();
    peer.join();
    REQUIRE((idle && *idle));
    CHECK((**idle).name == "Demodulator");
    CHECK((**idle).systems == std::vector<std::string>{"DVB-T"});
    REQUIRE((busy && *busy));
    CHECK((**busy).name == "Demodulator");
    CHECK((**busy).systems == std::vector<std::string>{"DVB-T2"});
    REQUIRE_FALSE(unnamed);
    CHECK(unnamed.error() == application::TunerError::failed);
}
TEST_CASE("USB inventory distinguishes an absent device from a bridge protocol refusal")
{
    testing::FakeBridge peer;
    REQUIRE(peer.listening());
    peer.run([](testing::FakeBridge& fake) {
        const auto control = fake.accept();
        static_cast<void>(fake.line(control));
        fake.send(control, "{\"ok\":false,\"protocol\":1,\"error\":\"protocol.unsupported\"}\n");
        fake.close(control);
    });
    adapters::UsbHostBackend backend(application::BackendRequest{peer.path(), 10ms});
    const auto inventory = backend.inventory()->list();
    REQUIRE_FALSE(inventory);
    CHECK(inventory.error() == application::TunerError::failed);
    peer.join();
}

#if !defined(_WIN32)

#include <csignal>
#include <sys/time.h>

namespace {

extern "C" void note_alarm(int) {}

/// @brief Delivers SIGALRM to the process every millisecond, with no restart of the calls it interrupts.
class AlarmEveryMillisecond final {
public:
    AlarmEveryMillisecond()
    {
        struct sigaction action{};
        action.sa_handler = note_alarm;
        sigemptyset(&action.sa_mask);
        sigaction(SIGALRM, &action, &previous_);
        const itimerval every{{0, 1000}, {0, 1000}};
        setitimer(ITIMER_REAL, &every, nullptr);
    }
    ~AlarmEveryMillisecond()
    {
        const itimerval never{};
        setitimer(ITIMER_REAL, &never, nullptr);
        sigaction(SIGALRM, &previous_, nullptr);
    }
    AlarmEveryMillisecond(const AlarmEveryMillisecond&) = delete;
    AlarmEveryMillisecond& operator=(const AlarmEveryMillisecond&) = delete;

private:
    struct sigaction previous_{};
};

} // namespace

TEST_CASE("A signal that interrupts the wait for the USB bridge does not end the exchange")
{
    testing::FakeBridge peer;
    REQUIRE(peer.listening());
    peer.run([&](testing::FakeBridge& fake) {
        sigset_t alarm;
        sigemptyset(&alarm);
        sigaddset(&alarm, SIGALRM);
        pthread_sigmask(SIG_BLOCK, &alarm, nullptr);
        const auto control = fake.accept();
        static_cast<void>(fake.line(control));
        std::this_thread::sleep_for(100ms);
        fake.send(control, greeting);
        static_cast<void>(fake.line(control));
        std::this_thread::sleep_for(100ms);
        fake.send(control, "{\"id\":1,\"ok\":true}\n");
        static_cast<void>(fake.line(control));
        std::this_thread::sleep_for(100ms);
        fake.send(control, "{\"id\":2,\"ok\":true,\"state\":\"locked\"}\n");
        const auto stream = fake.accept();
        static_cast<void>(fake.line(stream));
        fake.send(stream, greeting);
        static_cast<void>(fake.line(control));
        fake.close(stream);
        fake.close(control);
    });
    adapters::UsbHostSession bridge(peer.path(), 0, 2s);
    {
        const AlarmEveryMillisecond alarm;
        CHECK(bridge.start(domain::TerrestrialMultiplex(*domain::Frequency::from_hertz(546'000'000), 8'000'000, std::nullopt)));
    }
    bridge.stop();
    peer.join();
}

#endif