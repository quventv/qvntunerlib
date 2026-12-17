#include <algorithm>
#include <cstdint>
#include <initializer_list>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "adapters/tsduck/stream_component_reader.hpp"

using namespace qvn;
using adapters::DescriptorView;
using adapters::StreamComponentReader;
using adapters::StreamEntry;

namespace {

/// @brief Bytes of a descriptor loop.
using Bytes = std::vector<std::uint8_t>;

/// @brief Names a component in one line, so a case compares whole components.
class Text final : public domain::ServiceComponentVisitor<std::string> {
public:
    /// @inheritdoc
    std::string visit(const domain::VideoComponent& component) override
    {
        return "video " + number(component.pid()) + " " + number(static_cast<int>(component.codec()));
    }
    /// @inheritdoc
    std::string visit(const domain::AudioComponent& component) override
    {
        return "audio " + number(component.pid()) + " " + number(static_cast<int>(component.codec())) + " '" + component.language().text() +
            "' " + number(static_cast<int>(component.purpose()));
    }
    /// @inheritdoc
    std::string visit(const domain::SubtitleComponent& component) override
    {
        return "subtitle " + number(component.pid()) + " '" + component.language().text() + "' " + number(static_cast<int>(component.style())) + " " +
            number(component.composition_page()) + " " + number(component.ancillary_page());
    }
    /// @inheritdoc
    std::string visit(const domain::TeletextComponent& component) override
    {
        return "teletext " + number(component.pid()) + " '" + component.language().text() + "' " + number(static_cast<int>(component.purpose())) +
            " " + number(component.page());
    }
    /// @inheritdoc
    std::string visit(const domain::DataComponent& component) override
    {
        return "data " + number(component.pid()) + " " + number(component.stream_type());
    }

private:
    /// @brief Writes a number.
    /// @param value The number.
    /// @return Its digits.
    static std::string number(int value) { return std::to_string(value); }
};

/// @brief Names the components of a reading.
/// @param reading The reading.
/// @return One line for each component.
std::vector<std::string> texts(const adapters::StreamReading& reading)
{
    std::vector<std::string> listed;
    Text visitor;
    for (const auto& component : reading.components) { listed.push_back(component->accept(visitor)); }
    return listed;
}

/// @brief Owns a descriptor loop built from bytes and the views over it.
class Loop final {
public:
    /// @brief Takes the bytes of a loop.
    /// @param bytes The loop.
    explicit Loop(Bytes bytes) : bytes_(std::move(bytes)), split_(adapters::split_descriptors(bytes_)) {}
    /// @brief Joins descriptors into a loop.
    /// @param descriptors The descriptors, each with its tag and length.
    Loop(std::initializer_list<Bytes> descriptors) : Loop(join(descriptors)) {}
    /// @brief Reaches the descriptors.
    /// @return The views over the descriptors.
    [[nodiscard]] std::span<const DescriptorView> views() const { return split_.descriptors; }

private:
    /// @brief Joins descriptors into one run of bytes.
    /// @param descriptors The descriptors.
    /// @return The loop.
    static Bytes join(std::initializer_list<Bytes> descriptors)
    {
        Bytes all;
        for (const auto& each : descriptors) { all.insert(all.end(), each.begin(), each.end()); }
        return all;
    }

    /// @brief The loop.
    Bytes bytes_;
    /// @brief The loop split into descriptors.
    adapters::DescriptorSplit split_;
};

/// @brief Builds a descriptor.
/// @param tag The tag.
/// @param body The body.
/// @return The tag, the length and the body.
Bytes descriptor(std::uint8_t tag, const Bytes& body)
{
    Bytes bytes{tag, static_cast<std::uint8_t>(body.size())};
    bytes.insert(bytes.end(), body.begin(), body.end());
    return bytes;
}

/// @brief Builds a language entry.
/// @param code The three letters of the language.
/// @param type The audio type.
/// @return The entry.
Bytes language(const char* code, std::uint8_t type) { return {static_cast<std::uint8_t>(code[0]), static_cast<std::uint8_t>(code[1]), static_cast<std::uint8_t>(code[2]), type}; }

/// @brief Reads the stream of an entry.
/// @param pid The packet identifier.
/// @param stream_type The stream type.
/// @param loop The descriptors of the stream.
/// @return The reading.
adapters::StreamReading read(std::uint16_t pid, std::uint8_t stream_type, const Loop& loop)
{
    return StreamComponentReader().read(StreamEntry{pid, stream_type, loop.views()});
}

} // namespace

TEST_CASE("A video stream type names its codec and nothing else", "[tsduck][component]")
{
    /// @brief A stream type and the codec it names.
    struct Row {
        /// @brief The stream type.
        std::uint8_t type;
        /// @brief The number of the codec.
        int codec;
    };
    for (const auto& row : {Row{0x01, 0}, Row{0x02, 0}, Row{0x1B, 1}, Row{0x24, 2}, Row{0x33, 3}}) {
        CAPTURE(row.type);
        const auto reading = read(0x100, row.type, Loop{});
        CHECK(texts(reading) == std::vector<std::string>{"video 256 " + std::to_string(row.codec)});
        CHECK_FALSE(reading.conditional_access);
    }
}

TEST_CASE("An audio stream carries one component for each language its descriptor lists", "[tsduck][component]")
{
    const Loop two{descriptor(0x0A, [] { auto body = language("ITA", 0); const auto second = language("eng", 3); body.insert(body.end(), second.begin(), second.end()); return body; }())};

    const auto reading = read(0x101, 0x0F, two);

    CHECK(texts(reading) == std::vector<std::string>{"audio 257 1 'ita' 0", "audio 257 1 'eng' 3"});
}

TEST_CASE("An audio stream without a language descriptor still has one component", "[tsduck][component]")
{
    for (const auto& row : {std::pair<std::uint8_t, int>{0x03, 0}, {0x04, 0}, {0x0F, 1}, {0x11, 1}, {0x81, 2}, {0x87, 3}}) {
        CAPTURE(row.first);
        CHECK(texts(read(0x101, row.first, Loop{})) == std::vector<std::string>{"audio 257 " + std::to_string(row.second) + " '' 0"});
    }
}

TEST_CASE("A stream type the classifier names as a picture or a sound is read as one, with a codec the type does not name left unrecognised", "[tsduck][component]")
{
    /// @brief A stream type and the line its component reads as; the numbers are those of the codec enumerations.
    struct Row {
        /// @brief The stream type.
        std::uint8_t type;
        /// @brief The line.
        const char* text;
    };
    for (const auto& row : {Row{0x10, "video 256 4"}, Row{0x20, "video 256 4"}, Row{0x21, "video 256 4"}, Row{0x32, "video 256 4"}, Row{0x42, "video 256 4"}}) {
        CAPTURE(row.type);
        CHECK(texts(read(0x100, row.type, Loop{})) == std::vector<std::string>{row.text});
    }
    for (const auto& row : {Row{0x82, "audio 256 5 '' 0"}, Row{0x85, "audio 256 5 '' 0"}, Row{0x86, "audio 256 5 '' 0"}, Row{0x1C, "audio 256 6 '' 0"}}) {
        CAPTURE(row.type);
        CHECK(texts(read(0x100, row.type, Loop{})) == std::vector<std::string>{row.text});
    }
}

TEST_CASE("The audio type of a language entry maps to a purpose and a reserved type to none", "[tsduck][component]")
{
    for (const auto& row : {std::pair<std::uint8_t, int>{0, 0}, {1, 1}, {2, 2}, {3, 3}, {4, 0}, {0xFF, 0}}) {
        CAPTURE(row.first);
        const Loop loop{descriptor(0x0A, language("fra", row.first))};
        CHECK(texts(read(0x101, 0x03, loop)) == std::vector<std::string>{"audio 257 0 'fra' " + std::to_string(row.second)});
    }
}

TEST_CASE("A language code of anything but three letters reads as no language", "[tsduck][component]")
{
    const Loop digits{descriptor(0x0A, Bytes{'i', '1', 'a', 0})};
    const Loop spaces{descriptor(0x0A, Bytes{' ', ' ', ' ', 0})};

    CHECK(texts(read(0x101, 0x03, digits)) == std::vector<std::string>{"audio 257 0 '' 0"});
    CHECK(texts(read(0x101, 0x03, spaces)) == std::vector<std::string>{"audio 257 0 '' 0"});
}

TEST_CASE("A language descriptor with a partial entry skips that entry and keeps the whole ones", "[tsduck][component]")
{
    auto body = language("ita", 0);
    body.push_back('e');
    body.push_back('n');

    const auto reading = read(0x101, 0x03, Loop{descriptor(0x0A, body)});

    CHECK(texts(reading) == std::vector<std::string>{"audio 257 0 'ita' 0"});
}

TEST_CASE("A private stream takes its sound coding from the descriptor that names it, in any order", "[tsduck][component]")
{
    /// @brief A descriptor that names a sound coding.
    struct Row {
        /// @brief The tag.
        std::uint8_t tag;
        /// @brief The body.
        Bytes body;
        /// @brief The number of the codec.
        int codec;
    };
    for (const auto& row : {Row{0x6A, {}, 2}, Row{0x7A, {}, 3}, Row{0x7C, {}, 1}, Row{0x7B, {}, 5}, Row{0x7F, {0x15}, 4}}) {
        CAPTURE(row.tag);
        const Loop before{descriptor(row.tag, row.body), descriptor(0x0A, language("deu", 0))};
        const Loop after{descriptor(0x0A, language("deu", 0)), descriptor(row.tag, row.body)};
        const auto expected = std::vector<std::string>{"audio 258 " + std::to_string(row.codec) + " 'deu' 0"};

        CHECK(texts(read(0x102, 0x06, before)) == expected);
        CHECK(texts(read(0x102, 0x06, after)) == expected);
    }
}

TEST_CASE("An extension descriptor of another kind names no sound and an empty one is skipped", "[tsduck][component]")
{
    const auto other = read(0x102, 0x06, Loop{descriptor(0x7F, Bytes{0x08, 0x00})});
    const auto empty = read(0x102, 0x06, Loop{descriptor(0x7F, Bytes{})});

    CHECK(texts(other) == std::vector<std::string>{"data 258 6"});
    CHECK(texts(empty) == std::vector<std::string>{"data 258 6"});
}

TEST_CASE("A subtitling descriptor gives one component for each service and tells normal from hard of hearing", "[tsduck][component]")
{
    Bytes body;
    for (const auto& entry : {Bytes{'i', 't', 'a', 0x10, 0x00, 0x01, 0x00, 0x02}, Bytes{'i', 't', 'a', 0x20, 0x00, 0x03, 0x00, 0x03},
             Bytes{'f', 'r', 'a', 0x2F, 0x00, 0x04, 0x00, 0x05}}) {
        body.insert(body.end(), entry.begin(), entry.end());
    }

    const auto reading = read(0x103, 0x06, Loop{descriptor(0x59, body)});

    CHECK(texts(reading) == std::vector<std::string>{"subtitle 259 'ita' 0 1 2", "subtitle 259 'ita' 1 3 3", "subtitle 259 'fra' 1 4 5"});
}

TEST_CASE("A subtitling entry of a type outside the DVB ranges is skipped and so is a partial one", "[tsduck][component]")
{
    Bytes body;
    for (const auto& entry : {Bytes{'i', 't', 'a', 0x01, 0, 1, 0, 2}, Bytes{'i', 't', 'a', 0x0F, 0, 1, 0, 2}, Bytes{'i', 't', 'a', 0x30, 0, 1, 0, 2},
             Bytes{'i', 't', 'a', 0x11, 0, 7, 0, 7}}) {
        body.insert(body.end(), entry.begin(), entry.end());
    }
    body.push_back(0x10);

    const auto reading = read(0x103, 0x06, Loop{descriptor(0x59, body)});

    CHECK(texts(reading) == std::vector<std::string>{"subtitle 259 'ita' 0 7 7"});
}

TEST_CASE("A teletext descriptor gives the page a viewer types, with magazine zero standing for eight", "[tsduck][component]")
{
    Bytes body;
    for (const auto& entry : {Bytes{'i', 't', 'a', 0x09, 0x00}, Bytes{'e', 'n', 'g', 0x11, 0x77}, Bytes{'d', 'e', 'u', 0x28, 0x99}}) {
        body.insert(body.end(), entry.begin(), entry.end());
    }

    const auto reading = read(0x104, 0x06, Loop{descriptor(0x56, body)});

    CHECK(texts(reading) == std::vector<std::string>{"teletext 260 'ita' 0 100", "teletext 260 'eng' 1 177", "teletext 260 'deu' 4 899"});
}

TEST_CASE("A teletext entry with a reserved type or a page that is not decimal is skipped", "[tsduck][component]")
{
    Bytes body;
    for (const auto& entry : {Bytes{'i', 't', 'a', 0x31, 0x00}, Bytes{'i', 't', 'a', 0x09, 0xA0}, Bytes{'i', 't', 'a', 0x09, 0x0F},
             Bytes{'i', 't', 'a', 0x00, 0x11}, Bytes{'i', 't', 'a', 0x11, 0x23}}) {
        body.insert(body.end(), entry.begin(), entry.end());
    }
    body.push_back(0x01);

    const auto reading = read(0x104, 0x06, Loop{descriptor(0x46, body)});

    CHECK(texts(reading) == std::vector<std::string>{"teletext 260 'ita' 1 123"});
}

TEST_CASE("A stream that no descriptor classifies is one data component of its own stream type", "[tsduck][component]")
{
    const Loop unknown{descriptor(0xE0, Bytes{1, 2, 3}), descriptor(0x05, Bytes{})};

    CHECK(texts(read(0x200, 0x05, Loop{})) == std::vector<std::string>{"data 512 5"});
    CHECK(texts(read(0x200, 0xC0, unknown)) == std::vector<std::string>{"data 512 192"});
    CHECK(texts(read(0x200, 0x06, Loop{})) == std::vector<std::string>{"data 512 6"});
}

TEST_CASE("A stream with teletext, subtitles and a sound descriptor yields each of them", "[tsduck][component]")
{
    const Loop loop{descriptor(0x6A, Bytes{}), descriptor(0x56, Bytes{'i', 't', 'a', 0x09, 0x00}),
        descriptor(0x59, Bytes{'i', 't', 'a', 0x10, 0, 1, 0, 1})};

    const auto reading = read(0x105, 0x06, loop);

    CHECK(texts(reading) == std::vector<std::string>{"teletext 261 'ita' 0 100", "subtitle 261 'ita' 0 1 1", "audio 261 2 '' 0"});
}

TEST_CASE("A video stream ignores the descriptors that only other kinds use", "[tsduck][component]")
{
    const Loop loop{descriptor(0x59, Bytes{'i', 't', 'a', 0x10, 0, 1, 0, 1}), descriptor(0x0A, language("ita", 0))};

    CHECK(texts(read(0x100, 0x1B, loop)) == std::vector<std::string>{"video 256 1"});
}

TEST_CASE("A conditional access descriptor marks the stream and a short one is skipped", "[tsduck][component]")
{
    const auto marked = read(0x100, 0x1B, Loop{descriptor(0x09, Bytes{0x06, 0x04, 0xE1, 0x00})});
    const auto short_one = read(0x100, 0x1B, Loop{descriptor(0x09, Bytes{0x06, 0x04, 0xE1})});

    CHECK(marked.conditional_access);
    CHECK_FALSE(short_one.conditional_access);
}

TEST_CASE("The programme information loop announces conditional access only through a well formed descriptor", "[tsduck][component]")
{
    const StreamComponentReader reader;
    const Loop with{descriptor(0x0A, language("ita", 0)), descriptor(0x09, Bytes{0x06, 0x04, 0xE1, 0x00})};
    const Loop without{descriptor(0x0A, language("ita", 0))};
    const Loop short_one{descriptor(0x09, Bytes{0x06})};

    CHECK(reader.announces_conditional_access(with.views()));
    CHECK_FALSE(reader.announces_conditional_access(without.views()));
    CHECK_FALSE(reader.announces_conditional_access(short_one.views()));
    CHECK_FALSE(reader.announces_conditional_access({}));
}

TEST_CASE("The reader table answers to each descriptor tag once and to no other", "[tsduck][component]")
{
    auto tags = StreamComponentReader().handled_tags();
    std::ranges::sort(tags);

    CHECK(tags == std::vector<std::uint8_t>{0x09, 0x0A, 0x46, 0x56, 0x59, 0x6A, 0x7A, 0x7B, 0x7C, 0x7F});
}

TEST_CASE("A descriptor loop splits into its descriptors and stops at the first one that overruns", "[tsduck][component]")
{
    const Bytes whole{0x0A, 0x04, 'i', 't', 'a', 0x00, 0x7C, 0x00, 0x09, 0x02, 0x01};

    const auto split = adapters::split_descriptors(whole);

    REQUIRE(split.descriptors.size() == 2);
    CHECK(split.descriptors[0].tag == 0x0A);
    CHECK(split.descriptors[0].body.size() == 4);
    CHECK(split.descriptors[1].tag == 0x7C);
    CHECK(split.descriptors[1].body.empty());
    CHECK(split.truncated);
}

TEST_CASE("A descriptor loop that ends on a descriptor boundary is whole and a stray byte is not", "[tsduck][component]")
{
    CHECK_FALSE(adapters::split_descriptors(Bytes{}).truncated);
    CHECK(adapters::split_descriptors(Bytes{}).descriptors.empty());
    CHECK_FALSE(adapters::split_descriptors(Bytes{0x7C, 0x00}).truncated);
    CHECK(adapters::split_descriptors(Bytes{0x7C, 0x00, 0x09}).truncated);
    CHECK(adapters::split_descriptors(Bytes{0x7C, 0x00, 0x09}).descriptors.size() == 1);
    CHECK(adapters::split_descriptors(Bytes{0x7C, 0xFF}).truncated);
    CHECK(adapters::split_descriptors(Bytes{0x7C, 0xFF}).descriptors.empty());
}

TEST_CASE("An entry a descriptor reader leaves out is counted, and so is a descriptor that ends inside an entry", "[tsduck][component][counts]")
{
    SECTION("a language descriptor with a byte left over")
    {
        auto body = language("ita", 0);
        body.push_back('x');
        const auto reading = read(0x101, 0x0F, Loop{descriptor(0x0A, body)});
        CHECK(reading.truncated == 1);
        CHECK(reading.skipped == 0);
    }
    SECTION("a subtitling entry of a type that names no subtitles, and one that ends short")
    {
        Bytes body{'f', 'r', 'a', 0x05, 0, 4, 0, 5};
        body.insert(body.end(), {'d', 'e'});
        const auto reading = read(0x102, 0x06, Loop{descriptor(0x59, body)});
        CHECK(reading.skipped == 1);
        CHECK(reading.truncated == 1);
    }
    SECTION("a teletext entry of a purpose nobody knows, one with a digit that is none, and one that ends short")
    {
        const Bytes body{'d', 'e', 'u', 0x00, 0x77, 'd', 'e', 'u', 0x10, 0xA7, 'd', 'e'};
        const auto reading = read(0x103, 0x06, Loop{descriptor(0x56, body)});
        CHECK(reading.skipped == 2);
        CHECK(reading.truncated == 1);
    }
    SECTION("a conditional access descriptor too short to name a system")
    {
        const auto reading = read(0x104, 0x1B, Loop{descriptor(0x09, Bytes{0x01, 0x02})});
        CHECK(reading.skipped == 1);
        CHECK_FALSE(reading.conditional_access);
    }
    SECTION("a stream whose descriptors are whole counts nothing")
    {
        const auto reading = read(0x105, 0x0F, Loop{descriptor(0x0A, language("ita", 0))});
        CHECK(reading.skipped == 0);
        CHECK(reading.truncated == 0);
    }
}