/// @file Fuzzes the reader of a quirk table.
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <string_view>

#include "application/device_quirks.hpp"

/// @brief Runs one input of the fuzzer.
/// @param data The bytes of the input.
/// @param size The number of bytes.
/// @return Always 0.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size)
{
    using namespace qvn::application;
    const std::string_view text(reinterpret_cast<const char*>(data), size);
    const auto table = DeviceQuirkReader().read(text);
    if (!table.has_value()) {
        if (table.error().line == 0 && table.error().fault != QuirkFault::too_large) { std::abort(); }
        return 0;
    }
    // Identifiers come from the input itself, read as pairs.
    for (std::size_t at = 0; at + 4 <= size; at += 2) {
        const auto vendor = static_cast<std::uint16_t>((data[at] << 8) | data[at + 1]);
        const auto product = static_cast<std::uint16_t>((data[at + 2] << 8) | data[at + 3]);
        const auto found = table->find(vendor, product);
        // A table gives back the line of the device asked.
        if (found && (found->vendor_id != vendor || found->product_id != product)) { std::abort(); }
    }
    if (table->size() == 0 && table->find(std::uint16_t{0}, std::uint16_t{0})) { std::abort(); }
    static_cast<void>(table->find(std::nullopt, std::nullopt));
    return 0;
}