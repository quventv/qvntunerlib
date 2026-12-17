#include <cstdint>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "domain/service_component.hpp"
#include "domain/service_vocabulary.hpp"

using namespace qvn::domain;

namespace {

/// @brief A visitor that counts the instances alive.
class CountingVisitor final : public ServiceComponentVisitor<int> {
public:
    /// @brief Makes a visitor and counts it.
    /// @param alive Counts the visitors alive.
    explicit CountingVisitor(int& alive) : alive_(alive) { ++alive_; }
    /// @brief Stops counting the visitor.
    ~CountingVisitor() override { --alive_; }
    CountingVisitor(const CountingVisitor&) = delete;
    CountingVisitor& operator=(const CountingVisitor&) = delete;

    /// @inheritdoc
    int visit(const VideoComponent&) override { return 1; }
    /// @inheritdoc
    int visit(const AudioComponent&) override { return 2; }
    /// @inheritdoc
    int visit(const SubtitleComponent&) override { return 3; }
    /// @inheritdoc
    int visit(const TeletextComponent&) override { return 4; }
    /// @inheritdoc
    int visit(const DataComponent&) override { return 5; }

private:
    /// @brief Counts the visitors alive.
    int& alive_;
};

/// @brief Describes a component by its kind and the fields that kind owns.
class Describe final : public ServiceComponentVisitor<std::string> {
public:
    /// @inheritdoc
    std::string visit(const VideoComponent& component) override { return "video " + std::string(words_.name_of(component.codec())); }
    /// @inheritdoc
    std::string visit(const AudioComponent& component) override
    {
        return "audio " + std::string(words_.name_of(component.codec())) + " " + component.language().text() + " " + std::string(words_.name_of(component.purpose()));
    }
    /// @inheritdoc
    std::string visit(const SubtitleComponent& component) override
    {
        return "subtitle " + component.language().text() + " " + std::string(words_.name_of(component.style())) + " " + std::to_string(component.composition_page()) + "/" +
            std::to_string(component.ancillary_page());
    }
    /// @inheritdoc
    std::string visit(const TeletextComponent& component) override
    {
        return "teletext " + component.language().text() + " " + std::string(words_.name_of(component.purpose())) + " " + std::to_string(component.page());
    }
    /// @inheritdoc
    std::string visit(const DataComponent& component) override { return "data " + std::to_string(component.stream_type()); }

private:
    /// @brief Names the codecs and styles.
    ServiceVocabulary words_;
};

/// @brief Answers with a value that cannot be copied.
class Boxing final : public ServiceComponentVisitor<std::unique_ptr<std::uint16_t>> {
public:
    /// @inheritdoc
    std::unique_ptr<std::uint16_t> visit(const VideoComponent& component) override { return std::make_unique<std::uint16_t>(component.pid()); }
    /// @inheritdoc
    std::unique_ptr<std::uint16_t> visit(const AudioComponent& component) override { return std::make_unique<std::uint16_t>(component.pid()); }
    /// @inheritdoc
    std::unique_ptr<std::uint16_t> visit(const SubtitleComponent& component) override { return std::make_unique<std::uint16_t>(component.pid()); }
    /// @inheritdoc
    std::unique_ptr<std::uint16_t> visit(const TeletextComponent& component) override { return std::make_unique<std::uint16_t>(component.pid()); }
    /// @inheritdoc
    std::unique_ptr<std::uint16_t> visit(const DataComponent& component) override { return std::make_unique<std::uint16_t>(component.pid()); }
};

} // namespace

TEST_CASE("A visitor of components is destroyed through its base", "[domain][component]")
{
    int alive = 0;
    {
        const std::unique_ptr<ServiceComponentVisitor<int>> visitor = std::make_unique<CountingVisitor>(alive);
        REQUIRE(alive == 1);
    }
    CHECK(alive == 0);
}

TEST_CASE("Each kind of component is answered by its own member with the fields it was made with", "[domain][component]")
{
    std::vector<std::unique_ptr<ServiceComponent>> parts;
    parts.push_back(std::make_unique<VideoComponent>(PacketId(0x100), VideoCodec::hevc));
    parts.push_back(std::make_unique<AudioComponent>(PacketId(0x101), AudioCodec::eac3, LanguageCode("ita"), AudioPurpose::visual_commentary));
    parts.push_back(std::make_unique<AudioComponent>(PacketId(0x102), AudioCodec::mpeg, LanguageCode{}, AudioPurpose::unspecified));
    parts.push_back(std::make_unique<SubtitleComponent>(PacketId(0x103), LanguageCode("fra"), SubtitleStyle::hard_of_hearing, 2, 5));
    parts.push_back(std::make_unique<TeletextComponent>(PacketId(0x104), LanguageCode("deu"), TeletextPurpose::subtitles, TeletextPage(777)));
    parts.push_back(std::make_unique<DataComponent>(PacketId(0x105), 0x86));
    Describe describe;
    std::vector<std::string> said;

    for (const auto& part : parts) {
        said.push_back(part->accept(describe));
    }

    CHECK(said == std::vector<std::string>{"video hevc", "audio eac3 ita visual_commentary", "audio mpeg  unspecified", "subtitle fra hard_of_hearing 2/5",
                      "teletext deu subtitles 777", "data 134"});
}

TEST_CASE("A component reports the packet identifier it was made with, and a visitor can answer with a value that cannot be copied", "[domain][component]")
{
    const VideoComponent video(PacketId(0x1FFF), VideoCodec::mpeg2);
    const DataComponent data(PacketId(0), 0);
    Boxing boxing;

    CHECK(video.pid() == 0x1FFF);
    CHECK(data.pid() == 0);
    CHECK(*video.accept(boxing) == 0x1FFF);
    CHECK(*data.accept(boxing) == 0);
}

TEST_CASE("A component implementation that does not dispatch is refused", "[domain][component]")
{
    /// @brief A component that does not dispatch to a visitor.
    class Silent final : public ServiceComponent {
    public:
        /// @brief Makes a component.
        /// @param pid The packet identifier.
        explicit Silent(PacketId pid) : ServiceComponent(pid) {}

    private:
        /// @inheritdoc
        void dispatch_to(const DispatchBase&) const override {}
    } silent(PacketId(0x100));
    Describe describe;

    CHECK_THROWS_AS(silent.accept(describe), std::logic_error);
}