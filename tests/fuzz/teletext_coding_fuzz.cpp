/// @file Fuzzes the teletext error correcting codes.
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstdlib>

#include "application/teletext/hamming.hpp"

/// @brief Runs one input of the fuzzer.
/// @param data The bytes of the input.
/// @param size The number of bytes.
/// @return Always 0.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size)
{
    const qvn::application::teletext::Hamming84 nibbles;
    const qvn::application::teletext::Hamming2418 triplets;
    const qvn::application::teletext::OddParity parity;
    for (std::size_t at = 0; at < size; ++at) {
        if (const auto nibble = nibbles.decode(data[at])) {
            if (std::popcount(static_cast<unsigned>(nibbles.encode(*nibble) ^ data[at])) > 1) { std::abort(); }
        }
        if (const auto character = parity.decode(data[at])) {
            if (parity.encode(*character) != data[at]) { std::abort(); }
        }
    }
    for (std::size_t at = 0; at + 3 <= size; at += 3) {
        const std::uint32_t word = data[at] | (std::uint32_t{data[at + 1]} << 8) | (std::uint32_t{data[at + 2]} << 16);
        if (const auto value = triplets.decode(word)) {
            if (*value > qvn::application::teletext::Hamming2418::data_mask) { std::abort(); }
            if (std::popcount(triplets.encode(*value) ^ word) > 1) { std::abort(); }
        }
    }
    return 0;
}
