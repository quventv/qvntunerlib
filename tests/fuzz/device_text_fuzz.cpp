/// @file Fuzzes the device text filter.
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <string_view>

#include "application/device_passport.hpp"

/// @brief Runs one input of the fuzzer.
/// @param data The bytes of the input.
/// @param size The number of bytes.
/// @return Always 0.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size)
{
    const qvn::application::DeviceText name({reinterpret_cast<const char*>(data), size});
    const auto text = name.view();
    if (text.empty() || text.size() > qvn::application::DeviceText::max_length) { std::abort(); }
    for (const char each : text) {
        if (std::string_view("\\/#{}:").find(each) != std::string_view::npos || static_cast<unsigned char>(each) < 0x20 ||
            static_cast<unsigned char>(each) > 0x7E) {
            std::abort();
        }
    }
    if (text.front() == ' ' || text.back() == ' ') { std::abort(); }
    return 0;
}
