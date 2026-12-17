#include <set>
#include <string>
#include <string_view>

#include <catch2/catch_test_macros.hpp>

#include "../support/present.hpp"
#include "domain/service_vocabulary.hpp"

using namespace qvn::domain;

namespace {

/// @brief Names every enumerator of an enumeration, reads each name back and checks that no two share one.
/// @tparam Value The enumeration.
/// @tparam Name The callable that names a value.
/// @tparam Read The callable that reads a name.
/// @param last The last enumerator.
/// @param name Names a value.
/// @param read Reads a name.
template <typename Value, typename Name, typename Read>
void round_trip(Value last, Name name, Read read)
{
    std::set<std::string_view> seen;
    for (int each = 0; each <= static_cast<int>(last); ++each) {
        const auto value = static_cast<Value>(each);
        const auto text = name(value);
        REQUIRE_FALSE(text.empty());
        CHECK(seen.insert(text).second);
        const auto back = read(text);
        REQUIRE(back.has_value());
        CHECK(qvn::testing::present(back) == value);
    }
    CHECK_FALSE(read("").has_value());
    CHECK_FALSE(read("no such name").has_value());
}

} // namespace

TEST_CASE("Every value of a service description has a name that reads back to it", "[domain][vocabulary]")
{
    const ServiceVocabulary words;

    round_trip(VideoCodec::unrecognised, [&](VideoCodec value) { return words.name_of(value); }, [&](std::string_view name) { return words.video_codec(name); });
    round_trip(AudioCodec::unrecognised, [&](AudioCodec value) { return words.name_of(value); }, [&](std::string_view name) { return words.audio_codec(name); });
    round_trip(AudioPurpose::visual_commentary, [&](AudioPurpose value) { return words.name_of(value); }, [&](std::string_view name) { return words.audio_purpose(name); });
    round_trip(SubtitleStyle::hard_of_hearing, [&](SubtitleStyle value) { return words.name_of(value); }, [&](std::string_view name) { return words.subtitle_style(name); });
    round_trip(TeletextPurpose::hearing_impaired_subtitles, [&](TeletextPurpose value) { return words.name_of(value); }, [&](std::string_view name) { return words.teletext_purpose(name); });
    round_trip(ServiceKind::unclassified, [&](ServiceKind value) { return words.name_of(value); }, [&](std::string_view name) { return words.service_kind(name); });
}

TEST_CASE("A service kind is named by its code, and the names are the ones documents carry", "[domain][vocabulary]")
{
    CHECK(code_of(ServiceKind::television) == "television");
    CHECK(code_of(ServiceKind::radio) == "radio");
    CHECK(code_of(ServiceKind::data) == "data");
    CHECK(code_of(ServiceKind::unclassified) == "unclassified");
    CHECK(ServiceVocabulary().name_of(ServiceKind::radio) == code_of(ServiceKind::radio));
}

TEST_CASE("A name of another case or with a space is not a name", "[domain][vocabulary]")
{
    const ServiceVocabulary words;

    CHECK_FALSE(words.video_codec("H264").has_value());
    CHECK_FALSE(words.service_kind("television ").has_value());
    CHECK_FALSE(words.audio_purpose("Hearing_Impaired").has_value());
}
