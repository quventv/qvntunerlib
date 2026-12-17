#include <cstdint>
#include <optional>
#include <string>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <nlohmann/json.hpp>

#include "application/device_passport_documents.hpp"
#include "device_passport_fixtures.hpp"

using namespace qvn;
using application::DevicePassport;
using application::DeviceText;

namespace {

/// @brief Makes the passport of a device with nothing read beyond its model.
/// @return The passport.
DevicePassport bare()
{
    return qvn::testing::bare_passport();
}

/// @brief Writes a passport as a document and parses it.
/// @param passport The passport.
/// @return The document.
nlohmann::json described(const DevicePassport& passport)
{
    return nlohmann::json::parse(application::DevicePassportDocuments().describe(passport, "1.2.3"));
}

} // namespace

TEST_CASE("A passport with nothing read writes a null for each field it did not read", "[passport][document]")
{
    const auto document = described(bare());

    CHECK(document["schema"] == 1);
    CHECK(document["library"] == "1.2.3");
    CHECK(document["platform"] == "linux");
    CHECK(document["device"]["ordinal"] == 2);
    CHECK(document["device"]["vendorId"].is_null());
    CHECK(document["device"]["productId"].is_null());
    CHECK(document["device"]["model"] == "Tuner");
    CHECK(document["device"]["driver"]["name"].is_null());
    CHECK(document["device"]["driver"]["version"].is_null());
    CHECK(document["systems"] == nlohmann::json::array());
    CHECK(document["measures"] == nlohmann::json::array());
    CHECK(document["device"]["tunerGroup"].is_null());
    CHECK(document["probe"] == nlohmann::json::array());
    CHECK(document["notices"] == nlohmann::json::array());
    CHECK(document["trial"].is_null());
}

TEST_CASE("A full passport writes every field the schema names", "[passport][document]")
{
    const auto passport = qvn::testing::full_passport();

    const auto document = described(passport);

    CHECK(document["platform"] == "windows");
    CHECK(document["device"]["vendorId"] == "2040");
    CHECK(document["device"]["productId"] == "8268");
    CHECK(document["device"]["driver"]["name"] == "hcw 5.2");
    CHECK(document["device"]["driver"]["version"] == "10.0.1");
    const auto& system = document["systems"][0];
    CHECK(system["name"] == "DVB-T2");
    CHECK(system["frequencyHz"]["min"] == 47'000'000);
    CHECK(system["frequencyHz"]["max"] == 862'000'000);
    CHECK(system["symbolRate"].is_null());
    CHECK(system["bandwidthsHz"] == nlohmann::json::array({7'000'000, 8'000'000}));
    CHECK(system["modulations"] == nlohmann::json::array({"QPSK", "256-QAM"}));
    CHECK(system["features"]["multiplePlp"] == true);
    CHECK(system["features"]["diseqc"].is_null());
    CHECK(system["features"]["fecAuto"] == false);
    CHECK(document["measures"][0] == nlohmann::json{{"kind", "snr"}, {"unit", "dB"}, {"scale", "calibrated"}, {"source", "bda-vendor"}});
    CHECK(document["device"]["tunerGroup"] == 1);
    CHECK(document["probe"][0] == nlohmann::json{{"step", "topology"}, {"result", "ok"}, {"code", nullptr}});
    CHECK(document["probe"][1]["code"] == "tuner.failed");
    CHECK(document["notices"] == nlohmann::json::array({"BDA_UNKNOWN"}));
    CHECK(document["trial"] ==
        nlohmann::json{{"system", "DVB-T2"}, {"frequencyHz", 546000000}, {"result", "locked"}, {"lockMillis", 840}});
}

TEST_CASE("A passport document keeps its fields in the order the schema lists them", "[passport][document]")
{
    const auto text = application::DevicePassportDocuments().describe(bare(), "1.2.3");

    CHECK(text.starts_with(R"({"schema":1,"library":"1.2.3","platform":"linux","device":{"ordinal":2,"vendorId":null,)"));
    CHECK(text.find(R"("driver":{"name":null,"version":null},"tunerGroup":null,"state":"ready","connection":"unknown"},"systems":[],"measures":[],"probe":[],"notices":[],"trial":null})") != std::string::npos);
}

TEST_CASE("A passport document names no path, address or instance text", "[passport][document]")
{
    auto passport = bare();
    passport.device.model = DeviceText("Tuner \\\\?\\usb#vid_2040&pid_8268#5&2d5a&0&2#{guid}");
    passport.device.driver.name = DeviceText("C:\\Users\\Someone\\driver.sys");

    const auto text = application::DevicePassportDocuments().describe(passport, "1.2.3");

    CHECK(text.find("Someone") == std::string::npos);
    CHECK(text.find("5&2d5a") == std::string::npos);
    CHECK(text.find("guid") == std::string::npos);
    CHECK(described(passport)["device"]["model"] == "Tuner");
    CHECK(described(passport)["device"]["driver"]["name"] == "C");
}

TEST_CASE("A USB identifier is written as four lowercase hexadecimal digits, and zero or none as null", "[passport][document]")
{
    struct Case {
        std::optional<std::uint16_t> id;
        nlohmann::json expected;
    };
    const auto each = GENERATE(Case{std::nullopt, nullptr}, Case{0, nullptr}, Case{1, "0001"}, Case{0x00ab, "00ab"}, Case{0xABCD, "abcd"},
        Case{0xFFFF, "ffff"});
    auto passport = bare();
    passport.device.vendor_id = each.id;
    passport.device.product_id = each.id;

    const auto document = described(passport);

    CHECK(document["device"]["vendorId"] == each.expected);
    CHECK(document["device"]["productId"] == each.expected);
}

TEST_CASE("A trial that did not lock names the tuner failure and no lock time", "[passport][document]")
{
    auto passport = bare();
    passport.trial = application::TrialResult{application::DeliverySystem::dvb_c, 114'000'000, application::TunerError::no_signal, std::nullopt};

    CHECK(described(passport)["trial"] ==
        nlohmann::json{{"system", "DVB-C"}, {"frequencyHz", 114000000}, {"result", "tuner.no_signal"}, {"lockMillis", nullptr}});
}