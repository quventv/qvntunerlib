/// @file Fuzzes the identity of a service as a path and a request write it.
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <string_view>

#include "application/service_identity_text.hpp"
#include "qvntuner/channel_identity.hpp"

/// @brief Runs one input of the fuzzer.
/// @param data The bytes of the input.
/// @param size The number of bytes.
/// @return Always 0.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size)
{
    const std::string_view text(reinterpret_cast<const char*>(data), size);
    const auto parsed = qvntuner::parse_channel_identity(text);
    const auto inner = qvn::application::ServiceIdentityText::from_text(text);
    // The public reader and the routes read one grammar.
    if (parsed.has_value() != inner.has_value()) { std::abort(); }
    if (parsed) {
        if (parsed->original_network != inner->original_network || parsed->transport_stream != inner->transport_stream || parsed->service != inner->service.value()) { std::abort(); }
        const auto again = qvntuner::parse_channel_identity(qvntuner::to_string(*parsed));
        if (!again || !(*again == *parsed)) { std::abort(); }
    }
    // Any identity reads back from its own text.
    if (size >= 6) {
        const qvntuner::ChannelIdentity identity{static_cast<std::uint16_t>(data[0] | (data[1] << 8)), static_cast<std::uint16_t>(data[2] | (data[3] << 8)),
            static_cast<std::uint16_t>(data[4] | (data[5] << 8))};
        const auto back = qvntuner::parse_channel_identity(qvntuner::to_string(identity));
        if (!back || !(*back == identity)) { std::abort(); }
    }
    return 0;
}