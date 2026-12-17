/// @file Fuzzes any command line: the input split at zero bytes into arguments.
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <string_view>
#include <vector>

#include "host/host_options.hpp"

/// @brief Runs one input of the fuzzer.
/// @param data The bytes of the input.
/// @param size The number of bytes.
/// @return Always 0.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size)
{
    std::string_view line(reinterpret_cast<const char*>(data), size);
    std::vector<std::string_view> arguments;
    while (!line.empty()) {
        const std::size_t end = line.find('\0');
        arguments.push_back(line.substr(0, end));
        line.remove_prefix(end == std::string_view::npos ? line.size() : end + 1);
    }
    // The same arguments give the same verdict and words.
    const auto first = qvn::host::HostOptionsReader().read(arguments);
    const auto second = qvn::host::HostOptionsReader().read(arguments);
    if (first.has_value() != second.has_value() || (!first && first.error() != second.error())) { std::abort(); }
    return 0;
}