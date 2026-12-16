#include <algorithm>
#include <array>
#include <chrono>
#include <expected>
#include <filesystem>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "../support/eventually.hpp"
#include "../support/present.hpp"
#include "../support/recording_diagnostics.hpp"
#include "../support/scratch_path.hpp"
#include "application/silent_diagnostics.hpp"
#include "adapters/usbhost/usbhost_session.hpp"
#include "adapters/usbhost/usbhost_backend.hpp"

using namespace qvn;
using namespace std::chrono_literals;

TEST_CASE("An USB bridge refuses an unsupported carrier without opening a socket")
{
    testing::RecordingDiagnostics diagnostics;
    adapters::UsbHostSession bridge("not a socket", 0, 10ms, diagnostics);
    const auto frequency = *domain::Frequency::from_hertz(546'000'000);
    const auto width = bridge.start(domain::TerrestrialMultiplex(frequency, 9'000'000, std::nullopt));
    const auto slow_cable = bridge.start(domain::CableMultiplex(frequency, 99'999));
    const auto fast_cable = bridge.start(domain::CableMultiplex(frequency, 12'000'001));
    REQUIRE_FALSE(width);
    REQUIRE_FALSE(slow_cable);
    REQUIRE_FALSE(fast_cable);
    CHECK(width.error() == application::TunerError::failed);
    CHECK(slow_cable.error() == application::TunerError::failed);
    CHECK(fast_cable.error() == application::TunerError::failed);
}

TEST_CASE("A bridge that is not running is reported absent without waiting for it")
{
    const testing::ScratchPath path("qvn-no-bridge", ".sock");
    testing::RecordingDiagnostics diagnostics;
    // A limit far past the bound: a wait would show.
    adapters::UsbHostSession bridge(path.path().string(), 0, 60s, diagnostics);
    const auto asked = std::chrono::steady_clock::now();
    const auto inventory = bridge.device();
    const auto tuned = bridge.start(domain::TerrestrialMultiplex(*domain::Frequency::from_hertz(546'000'000), 8'000'000, std::nullopt));
    CHECK(std::chrono::steady_clock::now() - asked < 30s);
    REQUIRE(inventory);
    CHECK_FALSE(*inventory);
    REQUIRE_FALSE(tuned);
    CHECK(tuned.error() == application::TunerError::gone);
}

TEST_CASE("An absent bridge cannot be reported as a tuned USB device")
{
    testing::RecordingDiagnostics diagnostics;
    adapters::UsbHostSession bridge(std::string(4096, 'x'), 0, 10ms, diagnostics);
    const auto inventory = bridge.device();
    REQUIRE(inventory);
    CHECK_FALSE(*inventory);
    const auto tuned = bridge.start(domain::TerrestrialMultiplex(*domain::Frequency::from_hertz(546'000'000), 8'000'000, std::nullopt));
    REQUIRE_FALSE(tuned);
    CHECK(tuned.error() == application::TunerError::gone);
}

#include <array>
#include <string_view>
#include <atomic>
#include <thread>
#include "fake_bridge.hpp"

namespace {

constexpr std::string_view greeting = "{\"ok\":true,\"protocol\":3,\"server\":\"qvnusbdvb\",\"extension\":true}\n";


}

TEST_CASE("The USB bridge version two sends a split packet without losing its boundaries")
{
    std::array<std::string, 4> commands;
    std::atomic<unsigned> reads{0};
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
        // A whole read begins after the first part left.
        const auto seen = reads.load();
        static_cast<void>(qvn::testing::eventually([&] { return reads.load() >= seen + 2; }, 1s));
        fake.send(stream, packet.substr(82) + packet);
        fake.close(stream);
        fake.close(control);
    });
    testing::RecordingDiagnostics diagnostics;
    adapters::UsbHostSession bridge(peer.path(), 0, 1s, diagnostics);
    const auto carrier = domain::TerrestrialMultiplex(*domain::Frequency::from_hertz(546'000'000), 8'000'000, *domain::Plp::from(7));
    REQUIRE(bridge.start(carrier));
    std::vector<std::uint8_t> data;
    CHECK(qvn::testing::eventually([&] {
        const auto batch = bridge.packets();
        ++reads;
        data.insert(data.end(), batch.begin(), batch.end());
        return data.size() >= 376;
    }, 2s));
    REQUIRE(data.size() == 376);
    CHECK(data[0] == 0x47);
    CHECK(data[188] == 0x47);
    peer.join();
    CHECK(commands[0].find("\"protocol\":3") != std::string::npos);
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
    testing::RecordingDiagnostics diagnostics;
    adapters::UsbHostSession bridge(peer.path(), 0, 1s, diagnostics);
    REQUIRE(bridge.start(domain::TerrestrialMultiplex(*domain::Frequency::from_hertz(658'000'000), 8'000'000, std::nullopt)));
    const auto stated = bridge.signal();
    REQUIRE(stated);
    REQUIRE(stated->strength);
    REQUIRE(stated->noise_ratio);
    CHECK(qvn::testing::present(stated->strength).value == -58'000);
    CHECK(qvn::testing::present(stated->strength).unit == application::SignalUnit::millidecibel);
    CHECK(qvn::testing::present(stated->noise_ratio).value == 29'750);
    CHECK(qvn::testing::present(stated->noise_ratio).unit == application::SignalUnit::millidecibel);
    const auto unknown = bridge.signal();
    REQUIRE(unknown);
    CHECK_FALSE(unknown->locked);
    CHECK_FALSE(unknown->strength);
    CHECK_FALSE(unknown->noise_ratio);
    bridge.stop();
    peer.join();
}

TEST_CASE("The USB bridge gives the measures it states before a lock and loses none that it states again")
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
        const std::array<std::string_view, 6> answers{
            "{\"id\":3,\"ok\":true,\"state\":\"tuning\",\"strength_mdbm\":-80000}\n",
            "{\"id\":4,\"ok\":true,\"state\":\"no_signal\",\"strength_mdbm\":-75000}\n",
            "{\"id\":5,\"ok\":true,\"state\":\"no_signal\"}\n",
            "{\"id\":6,\"ok\":true,\"state\":\"no_signal\",\"strength_mdbm\":\"-70000\",\"cnr_mdb\":1.5}\n",
            "{\"id\":7,\"ok\":true,\"state\":\"locked\",\"strength_mdbm\":-62000,\"cnr_mdb\":31250,\"quality_percent\":93}\n",
            "{\"id\":8,\"ok\":true,\"state\":\"no_signal\",\"strength_mdbm\":-66000}\n"};
        for (const std::string_view answer : answers) {
            static_cast<void>(fake.line(control));
            fake.send(control, std::string(answer));
        }
        static_cast<void>(fake.line(control));
        fake.close(stream);
        fake.close(control);
    });
    testing::RecordingDiagnostics diagnostics;
    adapters::UsbHostSession bridge(peer.path(), 0, 1s, diagnostics);
    REQUIRE(bridge.start(domain::TerrestrialMultiplex(*domain::Frequency::from_hertz(546'000'000), 8'000'000, std::nullopt)));

    const auto tuning = bridge.signal();
    const auto carrier_alone = bridge.signal();
    const auto nothing = bridge.signal();
    const auto wrong_types = bridge.signal();
    const auto locked = bridge.signal();
    const auto lost = bridge.signal();

    REQUIRE((tuning && carrier_alone && nothing && wrong_types && locked && lost));
    CHECK_FALSE(tuning->locked);
    CHECK(qvn::testing::present(tuning->strength).value == -80'000);
    CHECK_FALSE(carrier_alone->locked);
    CHECK(qvn::testing::present(carrier_alone->strength).value == -75'000);
    CHECK_FALSE(carrier_alone->noise_ratio);
    CHECK_FALSE(nothing->locked);
    CHECK_FALSE(nothing->strength);
    CHECK_FALSE(wrong_types->locked);
    CHECK_FALSE(wrong_types->strength);
    CHECK_FALSE(wrong_types->noise_ratio);
    CHECK(locked->locked);
    CHECK(qvn::testing::present(locked->strength).value == -62'000);
    CHECK(qvn::testing::present(locked->noise_ratio).value == 31'250);
    CHECK(qvn::testing::present(locked->quality).value == 93);
    CHECK_FALSE(lost->locked);
    CHECK(qvn::testing::present(lost->strength).value == -66'000);
    CHECK_FALSE(lost->quality);
    bridge.stop();
    peer.join();
}

TEST_CASE("Data the bridge reports lost is a warning when the count grows, with counts only, and nothing when it stays or is not a count", "[usbhost][losses][log]")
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
        fake.send(control, "{\"id\":2,\"ok\":true,\"state\":\"locked\",\"overflows\":0,\"discarded_bytes\":0}\n");
        const auto stream = fake.accept();
        static_cast<void>(fake.line(stream));
        fake.send(stream, std::string(greeting));
        const std::array<std::string_view, 5> answers{
            "{\"id\":3,\"ok\":true,\"state\":\"locked\",\"overflows\":2,\"discarded_bytes\":0}\n",
            "{\"id\":4,\"ok\":true,\"state\":\"locked\",\"overflows\":2,\"discarded_bytes\":0}\n",
            "{\"id\":5,\"ok\":true,\"state\":\"locked\",\"overflows\":5,\"discarded_bytes\":1000}\n",
            "{\"id\":6,\"ok\":true,\"state\":\"locked\",\"overflows\":\"many\",\"discarded_bytes\":-4}\n",
            "{\"id\":7,\"ok\":true,\"state\":\"locked\"}\n"};
        for (const std::string_view answer : answers) {
            static_cast<void>(fake.line(control));
            fake.send(control, std::string(answer));
        }
        static_cast<void>(fake.line(control));
        fake.close(stream);
        fake.close(control);
    });
    testing::RecordingDiagnostics diagnostics;
    diagnostics.take_from(application::DiagnosticLevel::debug);
    adapters::UsbHostSession bridge(peer.path(), 0, 1s, diagnostics);
    REQUIRE(bridge.start(domain::TerrestrialMultiplex(*domain::Frequency::from_hertz(546'000'000), 8'000'000, std::nullopt)));
    const auto warnings = [&] { return diagnostics.count(application::DiagnosticLevel::warning); };
    REQUIRE(warnings() == 0);

    REQUIRE(bridge.signal());
    CHECK(warnings() == 1);
    REQUIRE(bridge.signal());
    CHECK(warnings() == 1);
    REQUIRE(bridge.signal());
    CHECK(warnings() == 3);
    REQUIRE(bridge.signal());
    REQUIRE(bridge.signal());
    CHECK(warnings() == 3);
    bridge.stop();
    peer.join();

    const auto lines = diagnostics.lines();
    const auto said = [&](std::string_view text) {
        return std::ranges::count_if(lines, [text](const auto& line) { return line.message == text; });
    };
    CHECK(said("The driver dropped data the bridge did not read in time: 2 more overflows (2 since the start).") == 1);
    CHECK(said("The driver dropped data the bridge did not read in time: 3 more overflows (5 since the start).") == 1);
    CHECK(said("The bridge discarded 1000 more bytes for want of a stream connection (1000 since the start).") == 1);
}

TEST_CASE("Bytes the bridge discarded before its stream connection was open are no warning, and the ones discarded after are", "[usbhost][losses][log]")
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
        fake.send(control, "{\"id\":2,\"ok\":true,\"state\":\"locked\",\"discarded_bytes\":4000}\n");
        const auto stream = fake.accept();
        static_cast<void>(fake.line(stream));
        fake.send(stream, std::string(greeting));
        const std::array<std::string_view, 3> answers{
            "{\"id\":3,\"ok\":true,\"state\":\"locked\",\"discarded_bytes\":9000}\n",
            "{\"id\":4,\"ok\":true,\"state\":\"locked\",\"discarded_bytes\":9000}\n",
            "{\"id\":5,\"ok\":true,\"state\":\"locked\",\"discarded_bytes\":9188}\n"};
        for (const std::string_view answer : answers) {
            static_cast<void>(fake.line(control));
            fake.send(control, std::string(answer));
        }
        static_cast<void>(fake.line(control));
        fake.close(stream);
        fake.close(control);
    });
    testing::RecordingDiagnostics diagnostics;
    diagnostics.take_from(application::DiagnosticLevel::debug);
    adapters::UsbHostSession bridge(peer.path(), 0, 1s, diagnostics);
    REQUIRE(bridge.start(domain::TerrestrialMultiplex(*domain::Frequency::from_hertz(546'000'000), 8'000'000, std::nullopt)));
    const auto warnings = [&] { return diagnostics.count(application::DiagnosticLevel::warning); };

    REQUIRE(bridge.signal());
    CHECK(warnings() == 0);
    REQUIRE(bridge.signal());
    CHECK(warnings() == 0);
    REQUIRE(bridge.signal());
    CHECK(warnings() == 1);
    bridge.stop();
    peer.join();

    const auto lines = diagnostics.lines();
    CHECK(std::ranges::any_of(lines, [](const auto& line) {
        return line.level == application::DiagnosticLevel::debug && line.message == "The bridge discarded 5000 bytes before its stream connection was open.";
    }));
    CHECK(std::ranges::any_of(lines, [](const auto& line) {
        return line.level == application::DiagnosticLevel::warning && line.message == "The bridge discarded 188 more bytes for want of a stream connection (9188 since the start).";
    }));
}

TEST_CASE("The USB bridge refuses the wrong protocol version and says so")
{
    testing::RecordingDiagnostics diagnostics;
    testing::FakeBridge peer;
    REQUIRE(peer.listening());
    peer.run([](testing::FakeBridge& fake) {
        const auto control = fake.accept();
        static_cast<void>(fake.line(control));
        fake.send(control, "{\"ok\":false,\"protocol\":1,\"error\":\"protocol.unsupported\"}\n");
        fake.close(control);
    });
    adapters::UsbHostSession bridge(peer.path(), 0, 10ms, diagnostics);
    const auto tuned = bridge.start(domain::TerrestrialMultiplex(*domain::Frequency::from_hertz(546'000'000), 8'000'000, std::nullopt));
    REQUIRE_FALSE(tuned);
    CHECK(tuned.error() == application::TunerError::failed);
    peer.join();
    CHECK(diagnostics.count(application::DiagnosticLevel::warning, "usbhost.bridge") == 1);
}

TEST_CASE("A USB bridge stream closure ends reception for each documented reason and is told at its level")
{
    testing::RecordingDiagnostics diagnostics;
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
        adapters::UsbHostSession bridge(peer.path(), 0, 10ms, diagnostics);
        const auto carrier = domain::TerrestrialMultiplex(*domain::Frequency::from_hertz(546'000'000), 8'000'000, std::nullopt);
        REQUIRE(bridge.start(carrier));
        const auto lost = bridge.signal();
        REQUIRE_FALSE(lost);
        CHECK(lost.error() == application::TunerError::gone);
        peer.join();
    }
    CHECK(diagnostics.count(application::DiagnosticLevel::warning, "usbhost.bridge") == 2);
    CHECK(diagnostics.count(application::DiagnosticLevel::debug, "usbhost.bridge") == 1);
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
    testing::RecordingDiagnostics diagnostics;
    adapters::UsbHostSession bridge(peer.path(), 0, 500ms, diagnostics);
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
TEST_CASE("The quality the bridge states is a share from 0 to 100 and anything else is left out")
{
    testing::FakeBridge peer;
    REQUIRE(peer.listening());
    peer.run([](testing::FakeBridge& fake) {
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
        int id = 2;
        for (const std::string_view quality : {"87", "0", "100", "101", "-1", "\"87\"", "87.5", "null"}) {
            static_cast<void>(fake.line(control));
            fake.send(control, "{\"id\":" + std::to_string(++id) + ",\"ok\":true,\"state\":\"locked\",\"quality_percent\":" + std::string(quality) + "}\n");
        }
        fake.close(stream);
        fake.close(control);
    });
    testing::RecordingDiagnostics diagnostics;
    adapters::UsbHostSession bridge(peer.path(), 0, 1s, diagnostics);
    REQUIRE(bridge.start(domain::TerrestrialMultiplex(*domain::Frequency::from_hertz(546'000'000), 8'000'000, std::nullopt)));
    std::vector<std::optional<long long>> read;
    for (int each = 0; each < 8; ++each) {
        const auto reading = bridge.signal();
        REQUIRE(reading);
        read.push_back(reading->quality ? std::optional<long long>(reading->quality->value) : std::nullopt);
        if (reading->quality) { CHECK(reading->quality->unit == application::SignalUnit::percent); }
    }
    bridge.stop();
    peer.join();
    CHECK(read == std::vector<std::optional<long long>>{87, 0, 100, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt});
}
TEST_CASE("A cable tune names its symbol rate and no bandwidth")
{
    std::string request;
    testing::FakeBridge peer;
    REQUIRE(peer.listening());
    peer.run([&](testing::FakeBridge& fake) {
        const auto control = fake.accept();
        static_cast<void>(fake.line(control));
        fake.send(control, greeting);
        request = fake.line(control);
        fake.send(control, "{\"id\":1,\"ok\":true}\n");
        static_cast<void>(fake.line(control));
        fake.send(control, "{\"id\":2,\"ok\":true,\"state\":\"locked\"}\n");
        const auto stream = fake.accept();
        static_cast<void>(fake.line(stream));
        fake.send(stream, greeting);
        static_cast<void>(fake.line(control));
        fake.close(stream);
        fake.close(control);
    });
    testing::RecordingDiagnostics diagnostics;
    adapters::UsbHostSession bridge(peer.path(), 0, 500ms, diagnostics);
    REQUIRE(bridge.start(domain::CableMultiplex(*domain::Frequency::from_hertz(114'000'000), 6'900'000)));
    bridge.stop();
    peer.join();
    CHECK(request.find("\"delivery_system\":\"DVBC\"") != std::string::npos);
    CHECK(request.find("\"symbol_rate\":6900000") != std::string::npos);
    CHECK(request.find("\"frequency_hz\":114000000") != std::string::npos);
    CHECK(request.find("bandwidth_hz") == std::string::npos);
    CHECK(request.find("\"plp\"") == std::string::npos);
}
TEST_CASE("A bridge that says no signal while a lock is awaited is waited on until the lock wait ends")
{
    testing::FakeBridge peer;
    REQUIRE(peer.listening());
    peer.run([&](testing::FakeBridge& fake) {
        const auto control = fake.accept();
        static_cast<void>(fake.line(control));
        fake.send(control, greeting);
        static_cast<void>(fake.line(control));
        fake.send(control, "{\"id\":1,\"ok\":true}\n");
        static_cast<void>(fake.line(control));
        fake.send(control, "{\"id\":2,\"ok\":true,\"state\":\"no_signal\"}\n");
        static_cast<void>(fake.line(control));
        fake.send(control, "{\"id\":3,\"ok\":true,\"state\":\"locked\"}\n");
        const auto stream = fake.accept();
        static_cast<void>(fake.line(stream));
        fake.send(stream, greeting);
        static_cast<void>(fake.line(control));
        fake.close(stream);
        fake.close(control);
    });
    testing::RecordingDiagnostics diagnostics;
    adapters::UsbHostSession bridge(peer.path(), 0, 2s, diagnostics);

    const auto started = bridge.start(domain::CableMultiplex(*domain::Frequency::from_hertz(114'000'000), 6'900'000));

    CHECK(started.has_value());
    bridge.stop();
    peer.join();
}

TEST_CASE("A bridge that never locks ends the start with no signal after the lock wait")
{
    testing::FakeBridge peer;
    REQUIRE(peer.listening());
    peer.run([&](testing::FakeBridge& fake) {
        const auto control = fake.accept();
        static_cast<void>(fake.line(control));
        fake.send(control, greeting);
        static_cast<void>(fake.line(control));
        fake.send(control, "{\"id\":1,\"ok\":true}\n");
        // Each reply carries the id of its request.
        for (int at = 0; at < 100; ++at) {
            if (fake.line(control).empty()) { break; }
            fake.send(control, "{\"id\":" + std::to_string(at + 2) + ",\"ok\":true,\"state\":\"no_signal\"}\n");
        }
        fake.close(control);
    });
    testing::RecordingDiagnostics diagnostics;
    adapters::UsbHostSession bridge(peer.path(), 0, 200ms, diagnostics);

    const auto started = bridge.start(domain::CableMultiplex(*domain::Frequency::from_hertz(114'000'000), 6'900'000));

    REQUIRE_FALSE(started.has_value());
    CHECK(started.error() == application::TunerError::no_signal);
    bridge.stop();
    peer.join();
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
        fake.send(control, "{\"id\":1,\"ok\":true,\"name\":\"Demodulator\",\"delivery_systems\":[\"DVBT\",\"DVBC\",\"ATSC\",7],\"state\":\"idle\"}\n");
        fake.close(control);
        const auto turned_away = fake.accept();
        static_cast<void>(fake.line(turned_away));
        fake.send(turned_away, "{\"ok\":false,\"protocol\":3,\"error\":\"control.busy\",\"name\":\"Demodulator\",\"delivery_systems\":[\"DVBT2\",\"DVBC\"]}\n");
        fake.close(turned_away);
        const auto anonymous = fake.accept();
        static_cast<void>(fake.line(anonymous));
        fake.send(anonymous, "{\"ok\":false,\"protocol\":3,\"error\":\"control.busy\"}\n");
        fake.close(anonymous);
    });
    testing::RecordingDiagnostics diagnostics;
    adapters::UsbHostSession bridge(peer.path(), 0, 10ms, diagnostics);
    const auto idle = bridge.device();
    const auto busy = bridge.device();
    const auto unnamed = bridge.device();
    peer.join();
    REQUIRE(idle);
    REQUIRE(busy);
    const auto& described_idle = qvn::testing::present(*idle);
    const auto& described_busy = qvn::testing::present(*busy);
    CHECK(described_idle.name == "Demodulator");
    CHECK(described_idle.link == application::DeviceLink::usb);
    CHECK(described_busy.link == application::DeviceLink::usb);
    CHECK(described_idle.systems == std::vector<std::string>{"DVB-T", "DVB-C"});
    CHECK(described_busy.name == "Demodulator");
    CHECK(described_busy.systems == std::vector<std::string>{"DVB-T2", "DVB-C"});
    REQUIRE_FALSE(unnamed);
    CHECK(unnamed.error() == application::TunerError::failed);
}
TEST_CASE("The USB inventory says a device is on USB with its identifiers, and that only tuner zero is made on it")
{
    testing::FakeBridge peer;
    REQUIRE(peer.listening());
    peer.run([](testing::FakeBridge& fake) {
        const auto control = fake.accept();
        static_cast<void>(fake.line(control));
        fake.send(control, std::string(greeting));
        static_cast<void>(fake.line(control));
        fake.send(control, "{\"id\":1,\"ok\":true,\"name\":\"Demodulator\",\"delivery_systems\":[\"DVBT\",\"DVBC\"],\"state\":\"idle\","
                           "\"capabilities\":{\"usb\":{\"vendor\":\"2040\",\"product\":\"8268\",\"bus\":2,\"port_path\":[1,3],\"serial\":\"0014248576\"},\"driver\":\"si2168\","
                           "\"frequency_hz\":{\"min\":48000000,\"max\":870000000},\"symbol_rate\":null,\"multiple_plp\":true,\"fec_auto\":true}}\n");
        fake.close(control);
    });
    const adapters::UsbHostBackend backend(application::BackendRequest{std::make_shared<application::SilentDiagnostics>(), peer.path(), 500ms});
    const auto inventory = backend.inventory();
    const auto listed = inventory->list();
    peer.join();

    REQUIRE(listed);
    REQUIRE(listed->size() == 1);
    CHECK(listed->front().link == application::DeviceLink::usb);
    CHECK(listed->front().vendor_id == std::uint16_t{0x2040});
    CHECK(listed->front().product_id == std::uint16_t{0x8268});
    CHECK(listed->front().identity == "usb:2040:8268:0014248576");
    CHECK(inventory->device_of_tuner(0, *listed) == std::optional<std::size_t>{0});
    CHECK_FALSE(inventory->device_of_tuner(1, *listed));
    CHECK_FALSE(inventory->device_of_tuner(0, std::span<const application::TunerDevice>{}));
}

TEST_CASE("The USB identity is the model and the serial number, else the bus and the ports, else nothing, and a member that is not well formed is left out", "[usbhost][identity]")
{
    struct Described {
        std::string_view usb;
        std::string_view identity;
    };
    const std::array<Described, 15> cases{{
        {R"({"vendor":"2040","product":"8268","bus":2,"port_path":[1,3],"serial":null})", "usb:2-1.3"},
        {R"({"vendor":"2040","product":"8268","bus":2,"port_path":[1,3],"serial":"A1B2"})", "usb:2040:8268:A1B2"},
        {R"({"vendor":"2040","product":"8268","bus":1,"port_path":null,"serial":null})", ""},
        {R"({"vendor":"2040","product":"8268","bus":2,"port_path":[1,300],"serial":""})", ""},
        {R"({"vendor":"2040","product":"8268","bus":"2","port_path":[1,3],"serial":7})", ""},
        {R"({"vendor":"2040","product":"8268","bus":3,"port_path":[1,2,3,4,5,6,7,8],"serial":null})", ""},
        {R"({"vendor":"2040","product":"8268","bus":3,"port_path":[1,2,3,4,5,6,7],"serial":null})", "usb:3-1.2.3.4.5.6.7"},
        {R"({"vendor":"0fe9","product":"00a1","bus":2,"port_path":[1],"serial":"A1B2"})", "usb:0fe9:00a1:A1B2"},
        {R"({"vendor":null,"product":"8268","bus":2,"port_path":[1],"serial":"A1B2"})", "usb:A1B2"},
        {R"({"vendor":"2040","product":"8268","bus":2,"port_path":[1,3],"serial":"A1B2","extra":1})", "usb:2040:8268:A1B2"},
        // An unusable serial is left out.
        {R"({"vendor":"2040","product":"8268","bus":2,"port_path":[1,3],"serial":"A1:B2"})", "usb:2-1.3"},
        {R"({"vendor":"2040","product":"8268","bus":2,"port_path":[1,3],"serial":"A1\u0007B2"})", "usb:2-1.3"},
        {R"({"vendor":"2040","product":"8268","bus":2,"port_path":[1,3],"serial":"0123456789012345678901234567890123456789012345678901234567890123"})",
         "usb:2040:8268:0123456789012345678901234567890123456789012345678901234567890123"},
        {R"({"vendor":"2040","product":"8268","bus":2,"port_path":[1,3],"serial":"01234567890123456789012345678901234567890123456789012345678901234"})", "usb:2-1.3"},
        {R"({"vendor":"2040","product":"8268","bus":2,"port_path":[1,3],"serial":"caf\u00e9"})", "usb:2-1.3"}}};
    testing::FakeBridge peer;
    REQUIRE(peer.listening());
    peer.run([&](testing::FakeBridge& fake) {
        for (const Described& each : cases) {
            const auto control = fake.accept();
            static_cast<void>(fake.line(control));
            fake.send(control, std::string(greeting));
            static_cast<void>(fake.line(control));
            fake.send(control, "{\"id\":1,\"ok\":true,\"name\":\"Demodulator\",\"delivery_systems\":[\"DVBT\"],\"state\":\"idle\",\"capabilities\":{\"usb\":" + std::string(each.usb) + "}}\n");
            fake.close(control);
        }
    });
    const adapters::UsbHostBackend backend(application::BackendRequest{std::make_shared<application::SilentDiagnostics>(), peer.path(), 500ms});
    std::vector<std::string> identities;
    for (std::size_t at = 0; at < cases.size(); ++at) {
        const auto listed = backend.inventory()->list();
        REQUIRE(listed);
        REQUIRE(listed->size() == 1);
        identities.push_back(listed->front().identity);
    }
    peer.join();

    for (std::size_t at = 0; at < cases.size(); ++at) {
        INFO("case " << at);
        CHECK(identities[at] == cases[at].identity);
    }
    // The model tells serials apart; the port does not.
    CHECK(identities[1] != identities[7]);
    CHECK(identities[1] == identities[9]);
}

TEST_CASE("A place that is not well formed is a warning told once, a place that is null is not, and no line holds the serial number", "[usbhost][identity][log]")
{
    const std::array<std::string_view, 4> usb_members{
        R"({"vendor":"2040","product":"8268","bus":2,"port_path":[1,3],"serial":"SECRET-77"})",
        R"({"vendor":"2040","product":"8268","bus":null,"port_path":null,"serial":null})",
        R"({"vendor":"2040","product":"8268","bus":"2","port_path":[1,3],"serial":"SECRET-77"})",
        R"({"vendor":"2040","product":"8268","bus":"2","port_path":[1,3],"serial":"SECRET-77"})"};
    testing::FakeBridge peer;
    REQUIRE(peer.listening());
    peer.run([&](testing::FakeBridge& fake) {
        for (const std::string_view usb : usb_members) {
            const auto control = fake.accept();
            static_cast<void>(fake.line(control));
            fake.send(control, std::string(greeting));
            static_cast<void>(fake.line(control));
            fake.send(control, "{\"id\":1,\"ok\":true,\"name\":\"Demodulator\",\"delivery_systems\":[\"DVBT\"],\"state\":\"idle\",\"capabilities\":{\"usb\":" + std::string(usb) + "}}\n");
            fake.close(control);
        }
    });
    const auto diagnostics = std::make_shared<testing::RecordingDiagnostics>();
    diagnostics->take_from(application::DiagnosticLevel::trace);
    const adapters::UsbHostBackend backend(application::BackendRequest{diagnostics, peer.path(), 500ms});
    const auto inventory = backend.inventory();
    // The backend warns once at its start of no decoder.
    const auto warnings = [&] { return diagnostics->count(application::DiagnosticLevel::warning, "usbhost.backend"); };
    const auto before = warnings();

    const auto whole = inventory->list();
    const auto after_whole = warnings();
    const auto unknown = inventory->list();
    const auto after_unknown = warnings();
    const auto refused = inventory->list();
    const auto after_refused = warnings();
    const auto refused_again = inventory->list();
    peer.join();

    REQUIRE((whole && unknown && refused && refused_again));
    REQUIRE((whole->size() == 1 && refused->size() == 1));
    CHECK(after_whole == before);
    CHECK(after_unknown == before);
    CHECK(after_refused == before + 1);
    CHECK(warnings() == before + 1);
    const auto lines = diagnostics->lines();
    CHECK(std::ranges::count_if(lines, [](const auto& line) { return line.message.find("is named by") != std::string::npos; }) == 4);
    CHECK(whole->front().identity == "usb:2040:8268:SECRET-77");
    CHECK(refused->front().identity == "usb:2040:8268:SECRET-77");
    for (const auto& line : lines) {
        CHECK(line.message.find("SECRET") == std::string::npos);
    }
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
    const adapters::UsbHostBackend backend(application::BackendRequest{std::make_shared<application::SilentDiagnostics>(), peer.path(), 10ms});
    const auto inventory = backend.inventory()->list();
    REQUIRE_FALSE(inventory);
    CHECK(inventory.error() == application::TunerError::failed);
    peer.join();
}

TEST_CASE("Bytes that start no packet are skipped and the packets after them are given whole")
{
    testing::FakeBridge peer;
    REQUIRE(peer.listening());
    peer.run([](testing::FakeBridge& fake) {
        const auto control = fake.accept();
        static_cast<void>(fake.line(control));
        fake.send(control, std::string(greeting));
        static_cast<void>(fake.line(control));
        fake.send(control, "{\"id\":1,\"ok\":true}\n");
        static_cast<void>(fake.line(control));
        fake.send(control, "{\"id\":2,\"ok\":true,\"state\":\"locked\"}\n");
        const auto stream = fake.accept();
        static_cast<void>(fake.line(stream));
        std::string packet(188, 'x');
        packet[0] = 0x47;
        fake.send(stream, std::string(greeting) + std::string(5, '\0') + packet + packet + packet);
        fake.close(stream);
        fake.close(control);
    });
    testing::RecordingDiagnostics diagnostics;
    adapters::UsbHostSession bridge(peer.path(), 0, 1s, diagnostics);
    REQUIRE(bridge.start(domain::TerrestrialMultiplex(*domain::Frequency::from_hertz(546'000'000), 8'000'000, std::nullopt)));
    std::vector<std::uint8_t> data;
    CHECK(qvn::testing::eventually([&] {
        const auto batch = bridge.packets();
        data.insert(data.end(), batch.begin(), batch.end());
        return data.size() >= 564;
    }, 300ms));
    peer.join();
    REQUIRE(data.size() == 564);
    for (std::size_t at = 0; at < data.size(); at += 188) { CHECK(data[at] == 0x47); }
}

TEST_CASE("The answer to a request that was given up is not taken for the answer to the next one")
{
    testing::FakeBridge peer;
    REQUIRE(peer.listening());
    peer.run([](testing::FakeBridge& fake) {
        const auto control = fake.accept();
        static_cast<void>(fake.line(control));
        fake.send(control, std::string(greeting));
        static_cast<void>(fake.line(control));
        fake.send(control, "{\"id\":1,\"ok\":true}\n");
        static_cast<void>(fake.line(control));
        fake.send(control, "{\"id\":1,\"ok\":true}\n{\"id\":2,\"ok\":true,\"state\":\"locked\"}\n");
        const auto stream = fake.accept();
        static_cast<void>(fake.line(stream));
        fake.send(stream, greeting);
        static_cast<void>(fake.line(control));
        fake.close(stream);
        fake.close(control);
    });
    testing::RecordingDiagnostics diagnostics;
    adapters::UsbHostSession bridge(peer.path(), 0, 1s, diagnostics);

    const auto started = bridge.start(domain::TerrestrialMultiplex(*domain::Frequency::from_hertz(546'000'000), 8'000'000, std::nullopt));

    CHECK(started);
    bridge.stop();
    peer.join();
}

TEST_CASE("A carrier or a tuner the bridge cannot serve is refused and the reason is written")
{
    testing::RecordingDiagnostics diagnostics;
    adapters::UsbHostSession absent_tuner("not a socket", 1, 10ms, diagnostics);
    adapters::UsbHostSession bridge("not a socket", 0, 10ms, diagnostics);
    const auto frequency = *domain::Frequency::from_hertz(546'000'000);

    const auto other_tuner = absent_tuner.start(domain::TerrestrialMultiplex(frequency, 8'000'000, std::nullopt));
    const auto satellite = bridge.start(domain::SatelliteMultiplex(*domain::Frequency::from_hertz(11'700'000'000), domain::Polarisation::horizontal, 27'500'000,
        domain::SatelliteGeneration::first));

    REQUIRE_FALSE(other_tuner);
    REQUIRE_FALSE(satellite);
    CHECK(other_tuner.error() == application::TunerError::failed);
    CHECK(satellite.error() == application::TunerError::failed);
    CHECK(diagnostics.count(application::DiagnosticLevel::warning, "usbhost.bridge") == 2);
}

TEST_CASE("The USB inventory lists the tuner a bridge describes, nothing for an absent bridge and the refusal of a bridge that gives none")
{
    testing::FakeBridge peer;
    REQUIRE(peer.listening());
    peer.run([](testing::FakeBridge& fake) {
        const auto control = fake.accept();
        static_cast<void>(fake.line(control));
        fake.send(control, std::string(greeting));
        static_cast<void>(fake.line(control));
        fake.send(control, "{\"id\":1,\"ok\":true,\"name\":\"Demodulator\",\"delivery_systems\":[\"DVBT\"],\"state\":\"idle\"}\n");
        fake.close(control);
        const auto anonymous = fake.accept();
        static_cast<void>(fake.line(anonymous));
        fake.send(anonymous, "{\"ok\":false,\"protocol\":3,\"error\":\"control.busy\"}\n");
        fake.close(anonymous);
    });
    const auto diagnostics = std::make_shared<testing::RecordingDiagnostics>();
    const adapters::UsbHostBackend present(application::BackendRequest{diagnostics, peer.path(), 500ms});
    const testing::ScratchPath nothing("qvn-no-bridge-backend", ".sock");
    const adapters::UsbHostBackend absent(application::BackendRequest{diagnostics, nothing.path().string(), 10ms});

    const auto listed = present.inventory()->list();
    const auto refused = present.inventory()->list();
    const auto missing = absent.inventory()->list();
    peer.join();

    REQUIRE(listed);
    REQUIRE(listed->size() == 1);
    CHECK(listed->front().name == "Demodulator");
    REQUIRE_FALSE(refused);
    CHECK(refused.error() == application::TunerError::failed);
    REQUIRE(missing);
    CHECK(missing->empty());
}

namespace {

/// @brief Starts a tune against a bridge that answers the greeting with the bytes given and leaves.
std::expected<void, application::TunerError> tune_against_greeting(std::string answer, testing::RecordingDiagnostics& diagnostics)
{
    testing::FakeBridge peer;
    REQUIRE(peer.listening());
    peer.run([answer = std::move(answer)](testing::FakeBridge& fake) {
        const auto control = fake.accept();
        static_cast<void>(fake.line(control));
        fake.send(control, answer);
        fake.close(control);
    });
    adapters::UsbHostSession bridge(peer.path(), 0, 1s, diagnostics);
    auto tuned = bridge.start(domain::TerrestrialMultiplex(*domain::Frequency::from_hertz(546'000'000), 8'000'000, std::nullopt));
    peer.join();
    return tuned;
}

} // namespace

TEST_CASE("A bridge that greets with text that is no JSON is refused as a failure and the refusal is told", "[usbhost][wire]")
{
    testing::RecordingDiagnostics diagnostics;

    const auto tuned = tune_against_greeting("this is not json\n", diagnostics);

    REQUIRE_FALSE(tuned);
    CHECK(tuned.error() == application::TunerError::failed);
    CHECK(diagnostics.count(application::DiagnosticLevel::warning, "usbhost.bridge") >= 1);
}

TEST_CASE("A bridge that greets with a JSON value that is no object is refused as a failure", "[usbhost][wire]")
{
    testing::RecordingDiagnostics diagnostics;

    const auto tuned = tune_against_greeting("[1,2,3]\n", diagnostics);

    REQUIRE_FALSE(tuned);
    CHECK(tuned.error() == application::TunerError::failed);
    CHECK(diagnostics.count(application::DiagnosticLevel::warning, "usbhost.bridge") >= 1);
}

TEST_CASE("A bridge that greets with a line past 4096 bytes and no line end is refused as a failure", "[usbhost][wire]")
{
    testing::RecordingDiagnostics diagnostics;

    const auto tuned = tune_against_greeting(std::string(5000, 'x'), diagnostics);

    REQUIRE_FALSE(tuned);
    CHECK(tuned.error() == application::TunerError::failed);
    CHECK(diagnostics.count(application::DiagnosticLevel::warning, "usbhost.bridge") >= 1);
}

TEST_CASE("A USB backend built with no multiplex decoder says so, and says that a bridge needs its socket")
{
    const auto diagnostics = std::make_shared<testing::RecordingDiagnostics>();

    const adapters::UsbHostBackend backend(application::BackendRequest{diagnostics, "", 10ms});

    CHECK(diagnostics->count(application::DiagnosticLevel::warning, "usbhost.backend") == 1);
    CHECK(diagnostics->count(application::DiagnosticLevel::info, "usbhost.backend") == 1);
    CHECK(backend.tuner(0) != nullptr);
}

#if !defined(_WIN32)

#include <csignal>
#include <sys/resource.h>
#include <sys/time.h>
#include <unistd.h>

namespace {

static_assert(std::atomic<unsigned>::is_always_lock_free, "A signal handler counts in it.");
std::atomic<unsigned> alarms{0};

extern "C" void note_alarm(int) { ++alarms; }

/// @brief Waits until signals have interrupted the client five times more.
void until_interrupted()
{
    const auto seen = alarms.load();
    static_cast<void>(qvn::testing::eventually([seen] { return alarms.load() >= seen + 5; }));
}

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
        until_interrupted();
        fake.send(control, greeting);
        static_cast<void>(fake.line(control));
        until_interrupted();
        fake.send(control, "{\"id\":1,\"ok\":true}\n");
        static_cast<void>(fake.line(control));
        until_interrupted();
        fake.send(control, "{\"id\":2,\"ok\":true,\"state\":\"locked\"}\n");
        const auto stream = fake.accept();
        static_cast<void>(fake.line(stream));
        fake.send(stream, greeting);
        static_cast<void>(fake.line(control));
        fake.close(stream);
        fake.close(control);
    });
    testing::RecordingDiagnostics diagnostics;
    adapters::UsbHostSession bridge(peer.path(), 0, 2s, diagnostics);
    {
        const AlarmEveryMillisecond alarm;
        CHECK(bridge.start(domain::TerrestrialMultiplex(*domain::Frequency::from_hertz(546'000'000), 8'000'000, std::nullopt)));
    }
    bridge.stop();
    peer.join();
}

TEST_CASE("A bridge is still reached from a descriptor that select could not take")
{
    rlimit limit{};
    if (getrlimit(RLIMIT_NOFILE, &limit) != 0) { SUCCEED("The limit of descriptors cannot be read here."); return; }
    constexpr rlim_t wanted = 1'200;
    const rlim_t before = limit.rlim_cur;
    if (limit.rlim_cur < wanted) {
        limit.rlim_cur = limit.rlim_max < wanted ? limit.rlim_max : wanted;
        if (setrlimit(RLIMIT_NOFILE, &limit) != 0 || limit.rlim_cur <= static_cast<rlim_t>(FD_SETSIZE) + 8) {
            limit.rlim_cur = before;
            setrlimit(RLIMIT_NOFILE, &limit);
            SUCCEED("This machine does not allow descriptors beyond the select limit.");
            return;
        }
    }
    std::vector<int> held;
    for (int fd = ::dup(0); fd >= 0; fd = ::dup(0)) {
        held.push_back(fd);
        if (fd > FD_SETSIZE) { break; }
    }

    testing::FakeBridge peer;
    const bool listening = peer.listening();
    if (listening) {
        peer.run([](testing::FakeBridge& fake) {
            const auto control = fake.accept();
            static_cast<void>(fake.line(control));
            fake.send(control, std::string(greeting));
            static_cast<void>(fake.line(control));
            fake.send(control, "{\"id\":1,\"ok\":true,\"name\":\"Demodulator\",\"delivery_systems\":[\"DVBT\"],\"state\":\"idle\"}\n");
            fake.close(control);
        });
    }
    testing::RecordingDiagnostics diagnostics;
    adapters::UsbHostSession bridge(peer.path(), 0, 100ms, diagnostics);
    const auto described = bridge.device();
    if (listening) { peer.join(); }
    for (const int fd : held) { if (fd >= 0) { ::close(fd); } }
    limit.rlim_cur = before;
    setrlimit(RLIMIT_NOFILE, &limit);

    REQUIRE(listening);
    REQUIRE(described);
    CHECK(qvn::testing::present(*described).name == "Demodulator");
}

#endif