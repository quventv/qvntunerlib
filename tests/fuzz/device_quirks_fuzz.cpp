/// @file Fuzzes the reader of a quirk table.
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <string_view>

#include "application/device_quirks.hpp"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size)
{
    using namespace qvn::application;
    const std::string_view text(reinterpret_cast<const char*>(data), size);
    const auto table = DeviceQuirkReader().read(text);
    if (!table.has_value()) {
        if (table.error().line == 0 && table.error().fault != QuirkFault::too_large) { std::abort(); }
        return 0;
    }
    for (std::uint32_t vendor = 0; vendor < 3; ++vendor) {
        static_cast<void>(table->find(static_cast<std::uint16_t>(vendor), static_cast<std::uint16_t>(vendor)));
    }
    return 0;
}