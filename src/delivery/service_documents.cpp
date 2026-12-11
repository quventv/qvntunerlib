#include "delivery/service_documents.hpp"

#include <format>
#include <optional>
#include <string_view>
#include <variant>
#include <vector>

#include "delivery/channel_lookup.hpp"
#include "delivery/hdhomerun_codecs.hpp"
#include "delivery/json_text.hpp"
#include "domain/service_vocabulary.hpp"

namespace qvn::delivery {

namespace {

/// @brief Writes a stream of a service as a JSON object.
class ComponentDocument final : public domain::ServiceComponentVisitor<std::string> {
public:
    std::string visit(const domain::VideoComponent& component) override
    {
        return std::format(R"({{"pid":{},"kind":"video","codec":"{}"}})", component.pid(), names_.name_of(component.codec()));
    }
    std::string visit(const domain::AudioComponent& component) override
    {
        return std::format(R"({{"pid":{},"kind":"audio","codec":"{}","language":{},"purpose":"{}"}})", component.pid(),
            names_.name_of(component.codec()), JsonText().quoted(component.language().view()), names_.name_of(component.purpose()));
    }
    std::string visit(const domain::SubtitleComponent& component) override
    {
        return std::format(R"({{"pid":{},"kind":"subtitle","language":{},"style":"{}","compositionPage":{},"ancillaryPage":{}}})",
            component.pid(), JsonText().quoted(component.language().view()), names_.name_of(component.style()), component.composition_page(),
            component.ancillary_page());
    }
    std::string visit(const domain::TeletextComponent& component) override
    {
        return std::format(R"({{"pid":{},"kind":"teletext","language":{},"purpose":"{}","page":{}}})", component.pid(),
            JsonText().quoted(component.language().view()), names_.name_of(component.purpose()), component.page());
    }
    std::string visit(const domain::DataComponent& component) override
    {
        return std::format(R"({{"pid":{},"kind":"data","streamType":{}}})", component.pid(), component.stream_type());
    }

private:
    domain::ServiceVocabulary names_;
};

/// @brief Names the coding a component carries, when it carries one the HDHomeRun protocol names.
using Coding = std::variant<std::monostate, domain::VideoCodec, domain::AudioCodec>;

/// @brief Gives the coding of a video or audio component, and nothing for the other kinds.
class CodingOf final : public domain::ServiceComponentVisitor<Coding> {
public:
    Coding visit(const domain::VideoComponent& component) override { return component.codec(); }
    Coding visit(const domain::AudioComponent& component) override { return component.codec(); }
    Coding visit(const domain::SubtitleComponent&) override { return std::monostate{}; }
    Coding visit(const domain::TeletextComponent&) override { return std::monostate{}; }
    Coding visit(const domain::DataComponent&) override { return std::monostate{}; }
};

} // namespace

std::string ServiceDocuments::members(const application::NumberedService& listed, const application::LogoCatalogue& logos) const
{
    const auto& service = listed.service;
    const auto& details = service.details;
    std::string logo(JsonText::null);
    if (const auto held = logos.info(ChannelLookup::identity_of(listed))) {
        logo = std::format(R"({{"version":"{}","contentType":"{}"}})", held->version, application::LogoKinds::media_type_of(held->kind));
    }
    return std::format(R"("number":{},"name":{},"originalNetwork":{},"transportStream":{},"service":{},"kind":"{}","provider":{},"scrambled":{},"highDefinition":{},"logo":{})",
        listed.number, JsonText().quoted(service.name), service.original_network, service.transport_stream, service.service.value(),
        code_of(details.kind), JsonText().quoted(details.provider), JsonText().flag(details.scrambled), JsonText().flag(details.high_definition), logo);
}

std::string ServiceDocuments::entry(const application::NumberedService& listed, const application::LogoCatalogue& logos) const
{
    return '{' + members(listed, logos) + '}';
}

std::string ServiceDocuments::channel(const application::NumberedService& listed, const application::LogoCatalogue& logos) const
{
    const auto& details = listed.service.details;
    std::string streams(JsonText::null);
    if (details.components) {
        streams = "[";
        ComponentDocument document;
        for (const auto& component : *details.components) {
            if (streams.size() > 1) { streams += ','; }
            streams += component->accept(document);
        }
        streams += ']';
    }
    return std::format(R"({{{},"serviceType":{},"components":{}}})", members(listed, logos),
        JsonText().number(details.service_type ? std::optional<std::int64_t>(*details.service_type) : std::nullopt), streams);
}

std::vector<std::string> ServiceDocuments::hdhomerun(const domain::ServiceDetails& details) const
{
    const HdHomeRunCodecs names;
    std::optional<std::string_view> video;
    std::optional<std::string_view> audio;
    if (details.components) {
        CodingOf coding;
        for (const auto& component : *details.components) {
            const auto found = component->accept(coding);
            if (const auto* codec = std::get_if<domain::VideoCodec>(&found); codec && !video) { video = names.name_of(*codec); }
            if (const auto* codec = std::get_if<domain::AudioCodec>(&found); codec && !audio) { audio = names.name_of(*codec); }
        }
    }
    std::vector<std::string> members;
    if (video) { members.push_back(std::format(R"("VideoCodec":"{}")", *video)); }
    if (audio) { members.push_back(std::format(R"("AudioCodec":"{}")", *audio)); }
    if (details.high_definition == true) { members.push_back(R"("HD":1)"); }
    if (details.scrambled == true) { members.push_back(R"("DRM":1)"); }
    return members;
}

} // namespace qvn::delivery
