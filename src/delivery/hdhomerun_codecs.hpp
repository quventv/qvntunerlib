#pragma once

#include <optional>
#include <string_view>
#include <utility>

#include "domain/service_component.hpp"

namespace qvn::delivery {

/// @brief Names the codecs of a stream the way HDHomeRun clients read them.
class HdHomeRunCodecs final {
public:
    /// @brief Gets the name of a video codec.
    /// @param codec The codec.
    /// @return The name, or nothing for a coding the protocol has no word for.
    [[nodiscard]] constexpr std::optional<std::string_view> name_of(domain::VideoCodec codec) const noexcept
    {
        switch (codec) {
        case domain::VideoCodec::mpeg2: return "MPEG2";
        case domain::VideoCodec::h264: return "H264";
        case domain::VideoCodec::hevc: return "HEVC";
        case domain::VideoCodec::vvc: return "VVC";
        case domain::VideoCodec::unrecognised: return std::nullopt;
        }
        std::unreachable();
    }

    /// @brief Gets the name of an audio codec.
    /// @param codec The codec.
    /// @return The name, or nothing for a coding the protocol has no word for.
    [[nodiscard]] constexpr std::optional<std::string_view> name_of(domain::AudioCodec codec) const noexcept
    {
        switch (codec) {
        case domain::AudioCodec::mpeg: return "MPEG";
        case domain::AudioCodec::aac: return "AAC";
        case domain::AudioCodec::ac3: return "AC3";
        case domain::AudioCodec::eac3: return "EAC3";
        case domain::AudioCodec::ac4: return "AC4";
        case domain::AudioCodec::dts: return "DTS";
        case domain::AudioCodec::unrecognised: return std::nullopt;
        }
        std::unreachable();
    }
};

} // namespace qvn::delivery
