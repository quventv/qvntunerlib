/// @file Fuzzes any datagram a stranger sends to the discovery port.
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <string_view>

#include "delivery/hdhomerun_discovery.hpp"

/// @brief Runs one input of the fuzzer.
/// @param data The bytes of the input.
/// @param size The number of bytes.
/// @return Always 0.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size)
{
    const qvn::delivery::HdHomeRunDiscovery device(0x10AB12CD, 1);
    // A request answered has a header, a checksum, one datagram.
    if (device.answers({data, size}) && (size < 8 || size > 1460)) { std::abort(); }
    // The reply takes one to 127 plain characters.
    const std::string_view address(reinterpret_cast<const char*>(data), size);
    const bool plain = std::ranges::all_of(address, [](char each) { return each > 0x20 && each < 0x7F; });
    const auto reply = device.reply(address);
    if (reply.has_value() != (!address.empty() && address.size() <= qvn::delivery::HdHomeRunDiscovery::longest_base_url && plain)) { std::abort(); }
    if (reply) {
        // It carries the address, states its length, is no request.
        const auto stated = static_cast<std::size_t>((static_cast<unsigned>((*reply)[2]) << 8) | (*reply)[3]);
        const bool carried = std::ranges::search(*reply, address).begin() != reply->end();
        if (reply->size() != stated + 8 || !carried || device.answers(*reply)) { std::abort(); }
    }
    return 0;
}