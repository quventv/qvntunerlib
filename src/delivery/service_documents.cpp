#include "delivery/service_documents.hpp"

#include <format>
#include <optional>
#include <string_view>

#include "delivery/json_text.hpp"
#include "domain/service_vocabulary.hpp"

namespace qvn::delivery {

namespace {

std::string flag(const std::optional<bool>& value)
{
    return value ? (*value ? "true" : "false") : "null";
}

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
            names_.name_of(component.codec()), JsonText().quoted(component.language()), names_.name_of(component.purpose()));
    }
    std::string visit(const domain::SubtitleComponent& component) override
    {
        return std::format(R"({{"pid":{},"kind":"subtitle","language":{},"style":"{}","compositionPage":{},"ancillaryPage":{}}})",
            component.pid(), JsonText().quoted(component.language()), names_.name_of(component.style()), component.composition_page(),
            component.ancillary_page());
    }
    std::string visit(const domain::TeletextComponent& component) override
    {
        return std::format(R"({{"pid":{},"kind":"teletext","language":{},"purpose":"{}","page":{}}})", component.pid(),
            JsonText().quoted(component.language()), names_.name_of(component.purpose()), component.page());
    }
    std::string visit(const domain::DataComponent& component) override
    {
        return std::format(R"({{"pid":{},"kind":"data","streamType":{}}})", component.pid(), component.stream_type());
    }

private:
    domain::ServiceVocabulary names_;
};

/// @brief Names the HDHomeRun codec of a stream, for a video or an audio stream.
struct CodecName {
    std::string_view video;
    std::string_view audio;
};

/// @brief Gives the HDHomeRun name of the codec of each stream that has one.
class CodecNames final : public domain::ServiceComponentVisitor<CodecName> {
public:
    CodecName visit(const domain::VideoComponent& component) override
    {
        switch (component.codec()) {
        case domain::VideoCodec::mpeg2: return {"MPEG2", {}};
        case domain::VideoCodec::h264: return {"H264", {}};
        case domain::VideoCodec::hevc: return {"HEVC", {}};
        case domain::VideoCodec::vvc: return {"VVC", {}};
        case domain::VideoCodec::unrecognised: return {};
        }
        return {};
    }
    CodecName visit(const domain::AudioComponent& component) override
    {
        switch (component.codec()) {
        case domain::AudioCodec::mpeg: return {{}, "MPEG"};
        case domain::AudioCodec::aac: return {{}, "AAC"};
        case domain::AudioCodec::ac3: return {{}, "AC3"};
        case domain::AudioCodec::eac3: return {{}, "EAC3"};
        case domain::AudioCodec::ac4: return {{}, "AC4"};
        case domain::AudioCodec::dts: return {{}, "DTS"};
        case domain::AudioCodec::unrecognised: return {};
        }
        return {};
    }
    CodecName visit(const domain::SubtitleComponent&) override { return {}; }
    CodecName visit(const domain::TeletextComponent&) override { return {}; }
    CodecName visit(const domain::DataComponent&) override { return {}; }
};

} // namespace

std::string ServiceDocuments::members(const application::NumberedService& listed) const
{
    const auto& service = listed.service;
    const auto& details = service.details;
    return std::format(R"("number":{},"name":{},"originalNetwork":{},"transportStream":{},"service":{},"kind":"{}","provider":{},"scrambled":{},"highDefinition":{})",
        listed.number, JsonText().quoted(service.name), service.original_network, service.transport_stream, service.service.value(),
        code_of(details.kind), JsonText().quoted(details.provider), flag(details.scrambled), flag(details.high_definition));
}

std::string ServiceDocuments::entry(const application::NumberedService& listed) const
{
    return '{' + members(listed) + '}';
}

std::string ServiceDocuments::channel(const application::NumberedService& listed) const
{
    const auto& details = listed.service.details;
    std::string streams = "null";
    if (details.components) {
        streams = "[";
        ComponentDocument document;
        for (const auto& component : *details.components) {
            if (streams.size() > 1) { streams += ','; }
            streams += component->accept(document);
        }
        streams += ']';
    }
    return std::format(R"({{{},"serviceType":{},"components":{}}})", members(listed),
        details.service_type ? std::to_string(*details.service_type) : std::string("null"), streams);
}

std::string ServiceDocuments::hdhomerun(const domain::ServiceDetails& details) const
{
    CodecName first;
    if (details.components) {
        CodecNames names;
        for (const auto& component : *details.components) {
            const auto named = component->accept(names);
            if (first.video.empty()) { first.video = named.video; }
            if (first.audio.empty()) { first.audio = named.audio; }
        }
    }
    std::string text;
    if (!first.video.empty()) { text += std::format(R"(,"VideoCodec":"{}")", first.video); }
    if (!first.audio.empty()) { text += std::format(R"(,"AudioCodec":"{}")", first.audio); }
    if (details.high_definition == true) { text += R"(,"HD":1)"; }
    if (details.scrambled == true) { text += R"(,"DRM":1)"; }
    return text;
}

} // namespace qvn::delivery
