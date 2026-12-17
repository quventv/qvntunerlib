#include <cstddef>
#include <cstdint>
#include <fstream>
#include <string>

#include <catch2/catch_test_macros.hpp>
#include <nlohmann/json.hpp>

#include "../application/teletext_page_builder.hpp"
#include "delivery/teletext_documents.hpp"
#include "delivery/teletext_routes.hpp"

using namespace qvn;
using application::teletext::TeletextCue;
using application::teletext::TeletextPage;

namespace {

/// @brief Reads the shared cases.
/// @return The document.
nlohmann::json cases()
{
    std::ifstream file(QVN_CONTRACT_DIR "/teletextCases.json");
    return nlohmann::json::parse(file);
}

/// @brief Gets the body of a document of the cases.
/// @param all The shared cases.
/// @param name The name of the document.
/// @return The body.
std::string body_of(const nlohmann::json& all, const char* name)
{
    return all.at("documents").at(name).at("body").get<std::string>();
}

} // namespace

TEST_CASE("The shared teletext cases are the documents the library writes", "[teletext][contract]")
{
    const auto all = cases();
    const delivery::TeletextDocuments documents;

    CHECK(documents.list({{1, 0x00, 0}, {1, 0x00, 2}, {1, 0x10, 0x0A0B}}, 42) == body_of(all, "list"));
    CHECK(documents.change({1, 0x10, 0x1F}, 7) == body_of(all, "change"));
    CHECK(documents.cue(TeletextCue{90'000, 180'000, {"Hello", "\xC3\xA8 qui"}}) == body_of(all, "cue"));
    CHECK(documents.page(TeletextPage(testing::TeletextPageBuilder().plain_header(1, 0x23, 3), 90'000)) == body_of(all, "page"));
}

TEST_CASE("The shared labels are the page numbers the library writes", "[teletext][contract]")
{
    const auto all = cases();
    const delivery::TeletextDocuments documents;

    for (const auto& each : all.at("labels")) {
        CHECK(documents.label(each.at("magazine").get<std::uint8_t>(), each.at("page").get<std::uint8_t>()) == each.at("text").get<std::string>());
    }
    CHECK(all.at("labels").size() == 2);
}

TEST_CASE("The shared limits are the defaults of the routes and the refusal they answer with", "[teletext][contract]")
{
    const auto all = cases();
    const auto& limits = all.at("limits");
    const delivery::TeletextRouteTimes defaults;

    CHECK(limits.at("streams").get<std::size_t>() == defaults.max_streams);
    CHECK(limits.at("waits").get<std::size_t>() == defaults.max_waits);
    CHECK(limits.at("longestWaitMilliseconds").get<long long>() == defaults.longest_wait.count());
    CHECK(limits.at("keepAliveMilliseconds").get<long long>() == defaults.keep_alive.count());
    CHECK(limits.at("refusal").at("status").get<int>() == 503);
    CHECK(limits.at("refusal").at("code").get<std::string>() == "teletext.busy");
}

TEST_CASE("The shared session limits are the defaults of the sessions the documents speak of", "[teletext][contract]")
{
    const auto all = cases();
    const auto& sessions = all.at("sessions");
    const application::teletext::TeletextSessionLimits defaults;

    CHECK(sessions.at("most").get<std::size_t>() == defaults.max_sessions);
    CHECK(sessions.at("idleMilliseconds").get<long long>() == defaults.idle_time.count());
    CHECK(sessions.at("silenceMilliseconds").get<long long>() == defaults.silence_patience.count());
}

TEST_CASE("The shared opening refusal is the one a session gives after its open wait", "[teletext][contract]")
{
    const auto all = cases();
    const auto& opening = all.at("limits").at("opening");

    CHECK(opening.at("status").get<int>() == 503);
    CHECK(opening.at("code").get<std::string>() == application::teletext::code_of(application::teletext::TeletextOpenError::opening));
    CHECK(opening.at("openWaitMilliseconds").get<long long>() == application::teletext::TeletextSessionLimits().open_wait.count());
}