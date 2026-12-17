#include <expected>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "domain/multiplex.hpp"
#include "host/device_choice.hpp"

using namespace qvn;
using application::TunerDevice;
using host::DeviceChoice;
using host::HostOptions;
using Catch::Matchers::ContainsSubstring;

namespace {

/// @brief Lists what it was given, or the failure it was given.
class FakeInventory final : public application::DeviceInventory {
public:
    /// @brief Takes the answer.
    /// @param answer The devices or the failure.
    explicit FakeInventory(std::expected<std::vector<TunerDevice>, application::TunerError> answer) : answer_(std::move(answer)) {}
    /// @inheritdoc
    [[nodiscard]] std::expected<std::vector<TunerDevice>, application::TunerError> list() const override { return answer_; }

private:
    /// @brief The answer.
    std::expected<std::vector<TunerDevice>, application::TunerError> answer_;
};

/// @brief A plan of one terrestrial carrier.
class TerrestrialPlan final : public application::CarrierPlan {
public:
    /// @inheritdoc
    [[nodiscard]] std::vector<application::CarrierAlternatives> groups() const override
    {
        return {application::CarrierAlternatives(std::make_shared<domain::TerrestrialMultiplex>(domain::Frequency::from_hertz(474'000'000).value(), 8'000'000u, std::nullopt))};
    }
};

/// @brief Makes options over a terrestrial plan.
/// @return The options.
HostOptions options_over_terrestrial_plan()
{
    HostOptions options;
    options.carrier_plan = std::make_shared<TerrestrialPlan>();
    return options;
}

/// @brief Makes a device.
/// @param name The name.
/// @param systems The delivery systems it receives.
/// @return The device.
TunerDevice device(std::string name, std::vector<std::string> systems)
{
    return TunerDevice{std::move(name), {}, std::move(systems)};
}

/// @brief Makes a maker of the inventory and counts how many times it is asked.
struct Maker {
    /// @brief Takes the devices the inventory lists.
    /// @param devices The devices.
    explicit Maker(std::vector<TunerDevice> devices) : answer(std::move(devices)) {}
    /// @brief Takes the failure the inventory gives.
    /// @param failure The failure.
    explicit Maker(application::TunerError failure) : answer(std::unexpected(failure)) {}

    /// @brief Gets a maker of the inventory.
    /// @return The maker; each call it answers counts in `asked`.
    [[nodiscard]] DeviceChoice::InventoryMaker maker()
    {
        return [this]() -> std::unique_ptr<application::DeviceInventory> {
            ++asked;
            return std::make_unique<FakeInventory>(answer);
        };
    }

    /// @brief What the inventory answers.
    std::expected<std::vector<TunerDevice>, application::TunerError> answer;
    /// @brief How many times the maker was asked.
    int asked = 0;
};

} // namespace

TEST_CASE("A host told no tuner takes the first one that receives the plan, not the first one", "[host][device]")
{
    Maker inventory(std::vector<TunerDevice>{device("Hauppauge WinTV-soloHD DVBC Tuner", {"DVB-C"}), device("Hauppauge WinTV-soloHD DVBT Tuner", {"DVB-T", "DVB-T2"})});

    const auto chosen = DeviceChoice().of(options_over_terrestrial_plan(), inventory.maker());

    REQUIRE(chosen.has_value());
    CHECK(chosen->source == "Hauppauge WinTV-soloHD DVBT Tuner");
    CHECK_THAT(chosen->notice, ContainsSubstring("'Hauppauge WinTV-soloHD DVBT Tuner'"));
    CHECK(chosen->routine);
}

TEST_CASE("A host keeps its default source when the first tuner receives the plan", "[host][device]")
{
    Maker inventory(std::vector<TunerDevice>{device("first", {"DVB-T"}), device("second", {"DVB-T"})});

    const auto chosen = DeviceChoice().of(options_over_terrestrial_plan(), inventory.maker());

    REQUIRE(chosen.has_value());
    CHECK(chosen->source == ":0");
    CHECK(chosen->notice.empty());
}

TEST_CASE("A host with only a cable tuner refuses a terrestrial plan and names the tuner", "[host][device]")
{
    Maker inventory(std::vector<TunerDevice>{device("Hauppauge WinTV-soloHD DVBC Tuner", {"DVB-C"})});

    const auto chosen = DeviceChoice().of(options_over_terrestrial_plan(), inventory.maker());

    REQUIRE_FALSE(chosen.has_value());
    CHECK_THAT(chosen.error(), ContainsSubstring("'Hauppauge WinTV-soloHD DVBC Tuner' (DVB-C)"));
    CHECK_THAT(chosen.error(), ContainsSubstring("DVB-T"));
    CHECK_THAT(chosen.error(), ContainsSubstring("--device"));
}

TEST_CASE("The refusal lists every tuner found with what it receives, and one that receives nothing as none", "[host][device]")
{
    Maker inventory(std::vector<TunerDevice>{device("Cable Tuner", {"DVB-C"}), device("Second Cable Tuner", {"DVB-C", "DVB-C2"}), device("odd", {"not-a-system"})});

    const auto chosen = DeviceChoice().of(options_over_terrestrial_plan(), inventory.maker());

    REQUIRE_FALSE(chosen.has_value());
    CHECK_THAT(chosen.error(), ContainsSubstring("asks for (DVB-T)"));
    CHECK_THAT(chosen.error(), ContainsSubstring("'Cable Tuner' (DVB-C), 'Second Cable Tuner' (DVB-C, DVB-C2), 'odd' (none)"));
}

TEST_CASE("A tuner named by the person is honoured, and says nothing when it receives the plan", "[host][device]")
{
    Maker inventory(std::vector<TunerDevice>{device("cable", {"DVB-C"}), device("terrestrial", {"DVB-T"})});
    auto options = options_over_terrestrial_plan();
    options.device = "terrestrial";
    options.device_named = true;

    const auto chosen = DeviceChoice().of(options, inventory.maker());

    REQUIRE(chosen.has_value());
    CHECK(chosen->source == "terrestrial");
    CHECK(chosen->notice.empty());
    CHECK_FALSE(chosen->unfit);
}

TEST_CASE("A tuner named by the person that receives nothing of the plan is honoured and the notice names it with both lists", "[host][device]")
{
    Maker inventory(std::vector<TunerDevice>{device("Hauppauge WinTV-soloHD DVBC Tuner", {"DVB-C"}), device("Hauppauge WinTV-soloHD DVBT Tuner", {"DVB-T", "DVB-T2"})});
    auto options = options_over_terrestrial_plan();
    options.device = "hauppauge wintv-solohd dvbc tuner";
    options.device_named = true;

    const auto chosen = DeviceChoice().of(options, inventory.maker());

    REQUIRE(chosen.has_value());
    CHECK(chosen->source == "hauppauge wintv-solohd dvbc tuner");
    CHECK(chosen->unfit);
    CHECK_FALSE(chosen->routine);
    CHECK_THAT(chosen->notice, ContainsSubstring("'Hauppauge WinTV-soloHD DVBC Tuner' receives DVB-C"));
    CHECK_THAT(chosen->notice, ContainsSubstring("asks for DVB-T"));
    CHECK_THAT(chosen->notice, ContainsSubstring("no carrier can be tried"));
    CHECK_THAT(chosen->notice, ContainsSubstring("--device"));
}

TEST_CASE("A position named as :n is judged as the tuner at that position", "[host][device]")
{
    Maker inventory(std::vector<TunerDevice>{device("cable", {"DVB-C"}), device("terrestrial", {"DVB-T"})});
    auto options = options_over_terrestrial_plan();
    options.device = ":0";
    options.device_named = true;
    const auto second = [&] {
        auto named = options;
        named.device = ":1";
        return named;
    }();

    const auto first_chosen = DeviceChoice().of(options, inventory.maker());
    const auto second_chosen = DeviceChoice().of(second, inventory.maker());

    REQUIRE(first_chosen.has_value());
    CHECK(first_chosen->unfit);
    CHECK(first_chosen->source == ":0");
    REQUIRE(second_chosen.has_value());
    CHECK_FALSE(second_chosen->unfit);
    CHECK(second_chosen->notice.empty());
}

TEST_CASE("A named tuner the inventory does not hold or does not list systems for is kept without a word", "[host][device]")
{
    auto options = options_over_terrestrial_plan();
    options.device_named = true;
    Maker other(std::vector<TunerDevice>{device("cable", {"DVB-C"})});
    Maker unlisted(std::vector<TunerDevice>{device("unlisted", {})});
    Maker failing(application::TunerError::failed);

    options.device = "somewhere else";
    const auto not_held = DeviceChoice().of(options, other.maker());
    options.device = ":7";
    const auto beyond = DeviceChoice().of(options, other.maker());
    options.device = "unlisted";
    const auto no_systems = DeviceChoice().of(options, unlisted.maker());
    options.device = "cable";
    const auto unreadable = DeviceChoice().of(options, failing.maker());

    for (const auto* each : {&not_held, &beyond, &no_systems, &unreadable}) {
        REQUIRE(each->has_value());
        CHECK((*each)->notice.empty());
        CHECK_FALSE((*each)->unfit);
    }
    CHECK(not_held->source == "somewhere else");
}

TEST_CASE("The quirk of a named tuner counts when it is judged", "[host][device]")
{
    auto options = options_over_terrestrial_plan();
    auto quirks = std::make_shared<application::DeviceQuirkTable>();
    REQUIRE(quirks->add(application::DeviceQuirk{0x2040, 0x8268, {application::DeliverySystem::dvb_t}}));
    options.quirks = quirks;
    TunerDevice quirked = device("quirked", {"DVB-T"});
    quirked.vendor_id = 0x2040;
    quirked.product_id = 0x8268;
    Maker inventory(std::vector<TunerDevice>{quirked});
    options.device = "quirked";
    options.device_named = true;

    const auto chosen = DeviceChoice().of(options, inventory.maker());

    REQUIRE(chosen.has_value());
    CHECK(chosen->unfit);
    CHECK_THAT(chosen->notice, ContainsSubstring("receives none"));
}

TEST_CASE("A recording named by --emulate leaves the inventory unread", "[host][device]")
{
    Maker inventory(std::vector<TunerDevice>{device("cable", {"DVB-C"})});
    auto options = options_over_terrestrial_plan();
    options.backend = "recording";
    options.device = "recording.ts";
    options.device_named = true;

    const auto chosen = DeviceChoice().of(options, inventory.maker());

    REQUIRE(chosen.has_value());
    CHECK(chosen->source == "recording.ts");
    CHECK(inventory.asked == 0);
}

TEST_CASE("A backend other than TSDuck takes its source as given and the inventory is not read", "[host][device]")
{
    Maker inventory(std::vector<TunerDevice>{device("cable", {"DVB-C"})});
    auto options = options_over_terrestrial_plan();
    options.backend = "hdhomerun";
    options.device = "192.0.2.7";

    const auto chosen = DeviceChoice().of(options, inventory.maker());

    REQUIRE(chosen.has_value());
    CHECK(chosen->source == "192.0.2.7");
    CHECK(inventory.asked == 0);
}

TEST_CASE("When the tuners cannot be listed the default stands and the notice says why", "[host][device]")
{
    Maker failing(application::TunerError::failed);
    Maker empty(std::vector<TunerDevice>{});
    const auto options = options_over_terrestrial_plan();

    const auto failed = DeviceChoice().of(options, failing.maker());
    const auto none = DeviceChoice().of(options, empty.maker());
    const auto absent = DeviceChoice().of(options, [] { return std::unique_ptr<application::DeviceInventory>(); });

    REQUIRE(failed.has_value());
    CHECK(failed->source == ":0");
    CHECK_THAT(failed->notice, ContainsSubstring("tuner.failed"));
    CHECK_FALSE(failed->routine);
    REQUIRE(none.has_value());
    CHECK(none->source == ":0");
    CHECK_THAT(none->notice, ContainsSubstring("No tuner was listed"));
    REQUIRE(absent.has_value());
    CHECK(absent->source == ":0");
    CHECK_FALSE(absent->notice.empty());
}

TEST_CASE("The quirk table of the host counts: a system it removes from a tuner does not make the tuner chosen", "[host][device]")
{
    auto options = options_over_terrestrial_plan();
    auto quirks = std::make_shared<application::DeviceQuirkTable>();
    REQUIRE(quirks->add(application::DeviceQuirk{0x2040, 0x8268, {application::DeliverySystem::dvb_t}}));
    options.quirks = quirks;
    TunerDevice quirked = device("quirked", {"DVB-T"});
    quirked.vendor_id = 0x2040;
    quirked.product_id = 0x8268;
    Maker inventory(std::vector<TunerDevice>{quirked, device("plain", {"DVB-T"})});

    const auto chosen = DeviceChoice().of(options, inventory.maker());

    REQUIRE(chosen.has_value());
    CHECK(chosen->source == "plain");
}

TEST_CASE("The refusal names each tuner with the systems its quirk leaves it", "[host][device]")
{
    auto options = options_over_terrestrial_plan();
    auto quirks = std::make_shared<application::DeviceQuirkTable>();
    REQUIRE(quirks->add(application::DeviceQuirk{0x2040, 0x8268, {application::DeliverySystem::dvb_t}}));
    options.quirks = quirks;
    TunerDevice quirked = device("quirked", {"DVB-T", "DVB-C"});
    quirked.vendor_id = 0x2040;
    quirked.product_id = 0x8268;
    Maker inventory(std::vector<TunerDevice>{quirked});

    const auto chosen = DeviceChoice().of(options, inventory.maker());

    REQUIRE_FALSE(chosen.has_value());
    CHECK_THAT(chosen.error(), ContainsSubstring("'quirked' (DVB-C)"));
    CHECK_THAT(chosen.error(), !ContainsSubstring("DVB-T, DVB-C"));
}

TEST_CASE("A tuner is named by --device, by the device key of the configuration and by --emulate, and by nothing else", "[host][device][options]")
{
    const std::vector<std::string_view> none;
    const std::vector<std::string_view> named{"--device", "Hauppauge"};
    const std::vector<std::string_view> emulated{"--emulate", "recording.ts"};

    const auto plain = host::HostOptionsReader().read(none, {});
    const auto by_option = host::HostOptionsReader().read(named, {});
    const auto by_configuration = host::HostOptionsReader().read(none, "device=From file\n");
    const auto by_emulation = host::HostOptionsReader().read(emulated, {});

    REQUIRE(plain.has_value());
    CHECK_FALSE(plain->device_named);
    CHECK(plain->device == ":0");
    REQUIRE(by_option.has_value());
    CHECK(by_option->device_named);
    CHECK(by_option->device == "Hauppauge");
    REQUIRE(by_configuration.has_value());
    CHECK(by_configuration->device_named);
    CHECK(by_configuration->device == "From file");
    REQUIRE(by_emulation.has_value());
    CHECK(by_emulation->device_named);
    CHECK(by_emulation->device == "recording.ts");
}