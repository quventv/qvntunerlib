/// @file Fuzzes the band plan table reader.
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <string_view>

#include "application/band_plan_registry.hpp"

/// @brief Runs one input of the fuzzer.
/// @param data The bytes of the input.
/// @param size The number of bytes.
/// @return Always 0.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size)
{
    const auto parsed = qvn::application::BandPlanRegistry::parse({reinterpret_cast<const char*>(data), size});
    if (!parsed) { return 0; }
    // Accepted plans must resolve by name and expand.
    for (const auto name : parsed->names()) {
        const auto plan = parsed->make(name);
        if (!plan) { std::abort(); }
        static_cast<void>((*plan)->carriers());
    }
    return 0;
}
