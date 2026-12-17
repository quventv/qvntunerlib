/// @file Fuzzes the native frontend over its routes.
#include <cstddef>
#include <cstdint>
#include <memory>

#include "native_rig.hpp"

using namespace qvn::delivery;
using namespace qvn::delivery::testing;

/// @brief Runs one input of the fuzzer.
/// @param data The bytes of the input.
/// @param size The number of bytes.
/// @return Always 0.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size)
{
    if (size > HttpDeliveryFrontend::largest_body + 8192) {
        return 0;
    }
    // A rig for each input, so a crash replays.
    const auto rig = std::make_unique<NativeRig>();
    static_cast<void>(rig->probe.exercise({data, size}));
    return 0;
}