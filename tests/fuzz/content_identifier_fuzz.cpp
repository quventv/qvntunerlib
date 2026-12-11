/// @file Fuzzes the content identifier descriptor of an event.
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "adapters/tsduck/event_descriptor_reader.hpp"
#include "application/silent_diagnostics.hpp"

namespace {

/// @brief Checks the text of a CRID the reader gave.
/// @param crid The CRID.
void check(const std::string& crid)
{
    constexpr std::string_view scheme = "crid://";
    // A CRID is the scheme and at most the 255 bytes one entry holds.
    if (!crid.empty() && (!crid.starts_with(scheme) || crid.size() > scheme.size() + 255)) { std::abort(); }
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size)
{
    qvn::application::SilentDiagnostics diagnostics;
    const qvn::adapters::EventDescriptorReader reader([](std::span<const std::uint8_t> bytes) { return std::string(bytes.begin(), bytes.end()); }, diagnostics);
    // The bytes as the body of one descriptor of tag 0x76, with every length from 0 to 255.
    const std::size_t body = std::min<std::size_t>(size, 255);
    std::vector<std::uint8_t> loop{0x76, static_cast<std::uint8_t>(body)};
    loop.insert(loop.end(), data, data + body);
    // The bytes as a whole loop, whatever tags and lengths they say.
    for (const auto& bytes : {loop, std::vector<std::uint8_t>(data, data + size)}) {
        const auto split = qvn::adapters::split_descriptors(bytes);
        const auto reading = reader.read(split.descriptors);
        check(reading.details.series_crid);
        check(reading.details.episode_crid);
    }
    return 0;
}