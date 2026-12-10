#pragma once

#include <array>
#include <cstdint>
#include <vector>

#include "teletext_page_builder.hpp"
#include "teletext_stream_builder.hpp"

namespace qvn::testing {

/// @brief Writes the transport stream of a teletext service of two pages.
/// @param pid The PID of the teletext.
/// @return The bytes: one PES packet of one transport packet for page 0x10 of magazine 1, with its header, two rows and a time stamp of
/// 90000, then one for page 0x11 with a header, a row and a time stamp of 180000.
[[nodiscard]] inline std::vector<std::uint8_t> service_stream(std::uint16_t pid)
{
    const TeletextStreamBuilder stream;
    const TeletextPageBuilder pages;
    std::vector<std::uint8_t> all;
    const auto add = [&all](const std::vector<std::array<std::uint8_t, 188>>& packets) {
        for (const auto& each : packets) { all.insert(all.end(), each.begin(), each.end()); }
    };
    add(stream.transport(pid,
        stream.pes({stream.unit(1, 0, pages.header_data(0x10, 0, {}, "First")), stream.unit(1, 1, pages.text("one")),
                       stream.unit(1, 2, pages.text("two"))}, true, 0, 90'000), 0));
    add(stream.transport(pid, stream.pes({stream.unit(1, 0, pages.header_data(0x11, 0)), stream.unit(1, 1, pages.text("next"))}, true, 0, 180'000), 1));
    return all;
}

} // namespace qvn::testing