/// @file Fuzzes the address of a teletext page as a label.
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <string_view>

#include "qvntuner/teletext.hpp"

/// @brief Runs one input of the fuzzer.
/// @param data The bytes of the input.
/// @param size The number of bytes.
/// @return Always 0.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size)
{
    using qvntuner::TeletextAddress;
    const std::string_view text(reinterpret_cast<const char*>(data), size);
    if (const auto address = TeletextAddress::from_label(text)) {
        const auto label = address->label();
        const std::string_view written(label.data(), label.size());
        // A label has three characters and reads back.
        if (written.size() != 3 || address->magazine() < 1 || address->magazine() > 8 || text.size() != 3) { std::abort(); }
        for (const char each : written.substr(1)) {
            if (!((each >= '0' && each <= '9') || (each >= 'a' && each <= 'f'))) { std::abort(); }
        }
        const auto again = TeletextAddress::from_label(written);
        if (!again || !(*again == *address)) { std::abort(); }
        const auto parts = TeletextAddress::from_parts(address->magazine(), address->page());
        if (!parts || !(*parts == *address)) { std::abort(); }
    }
    if (size >= 2) {
        const auto parts = TeletextAddress::from_parts(data[0], data[1]);
        if (parts.has_value() != (data[0] >= 1 && data[0] <= 8)) { std::abort(); }
        if (parts) {
            const auto label = parts->label();
            const auto back = TeletextAddress::from_label(std::string_view(label.data(), label.size()));
            if (!back || !(*back == *parts)) { std::abort(); }
        }
    }
    return 0;
}