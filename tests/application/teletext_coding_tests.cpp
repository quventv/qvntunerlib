#include <array>
#include <bit>
#include <cstdint>

#include <catch2/catch_test_macros.hpp>

#include "../support/present.hpp"
#include "application/teletext/hamming.hpp"

using namespace qvn::application::teletext;

TEST_CASE("The Hamming 8/4 code words are the ones of the teletext standard", "[teletext][coding]")
{
    constexpr std::array<std::uint8_t, 16> standard{0x15, 0x02, 0x49, 0x5E, 0x64, 0x73, 0x38, 0x2F, 0xD0, 0xC7, 0x8C, 0x9B, 0xA1, 0xB6, 0xFD, 0xEA};
    const Hamming84 code;
    for (std::uint8_t data = 0; data < 16; ++data) {
        INFO(static_cast<int>(data));
        CHECK(code.encode(data) == standard[data]);
    }
}

TEST_CASE("A Hamming 8/4 byte gives its data back, with one wrong bit mended and two refused", "[teletext][coding]")
{
    const Hamming84 code;
    unsigned wrong_roundtrip = 0;
    unsigned wrong_single = 0;
    unsigned wrong_double = 0;
    for (std::uint8_t data = 0; data < 16; ++data) {
        const std::uint8_t word = code.encode(data);
        const auto exact = code.decode(word);
        wrong_roundtrip += !exact.has_value() || *exact != data;
        for (unsigned first = 0; first < 8; ++first) {
            const auto single = code.decode(static_cast<std::uint8_t>(word ^ (1U << first)));
            wrong_single += !single.has_value() || *single != data;
            for (unsigned second = first + 1; second < 8; ++second) {
                wrong_double += code.decode(static_cast<std::uint8_t>(word ^ (1U << first) ^ (1U << second))).has_value();
            }
        }
    }
    CHECK(wrong_roundtrip == 0);
    CHECK(wrong_single == 0);
    CHECK(wrong_double == 0);
}

TEST_CASE("Of the 256 bytes, 144 are a Hamming 8/4 word or one bit from one", "[teletext][coding]")
{
    const Hamming84 code;
    unsigned readable = 0;
    for (unsigned word = 0; word < 256; ++word) { readable += code.decode(static_cast<std::uint8_t>(word)).has_value(); }
    CHECK(readable == 144);
}

TEST_CASE("The data bits of a Hamming 24/18 word sit in the positions the standard gives them", "[teletext][coding]")
{
    constexpr std::array<unsigned, 18> positions{3, 5, 6, 7, 9, 10, 11, 12, 13, 14, 15, 17, 18, 19, 20, 21, 22, 23};
    const Hamming2418 code;
    for (unsigned data_bit = 0; data_bit < 18; ++data_bit) {
        INFO(data_bit);
        const std::uint32_t word = code.encode(1U << data_bit);
        CHECK(((word >> (positions[data_bit] - 1U)) & 1U) == 1U);
    }
    for (const unsigned parity_position : {1U, 2U, 4U, 8U, 16U}) {
        CHECK(((code.encode(0) >> (parity_position - 1U)) & 1U) == 1U);
    }
}

TEST_CASE("Every Hamming 24/18 word has odd parity as a whole and in each of its five groups", "[teletext][coding]")
{
    const Hamming2418 code;
    unsigned wrong = 0;
    for (std::uint32_t data = 0; data <= Hamming2418::data_mask; data += 7) {
        const std::uint32_t word = code.encode(data);
        wrong += std::popcount(word) % 2 == 0;
        for (unsigned group = 0; group < 5; ++group) {
            unsigned parity = 0;
            for (unsigned bit = 0; bit < 23; ++bit) {
                if (((bit + 1U) & (1U << group)) != 0) { parity ^= (word >> bit) & 1U; }
            }
            wrong += parity != 1U;
        }
        wrong += (word >> 24) != 0;
    }
    CHECK(wrong == 0);
}

TEST_CASE("A Hamming 24/18 word gives its data back, with one wrong bit mended", "[teletext][coding]")
{
    const Hamming2418 code;
    unsigned wrong_roundtrip = 0;
    unsigned wrong_single = 0;
    for (std::uint32_t data = 0; data <= Hamming2418::data_mask; ++data) {
        const std::uint32_t word = code.encode(data);
        const auto exact = code.decode(word);
        wrong_roundtrip += !exact.has_value() || *exact != data;
        for (unsigned bit = 0; bit < 24; ++bit) {
            const auto single = code.decode(word ^ (1U << bit));
            wrong_single += !single.has_value() || *single != data;
        }
    }
    CHECK(wrong_roundtrip == 0);
    CHECK(wrong_single == 0);
}

TEST_CASE("A Hamming 24/18 word with two wrong bits is refused", "[teletext][coding]")
{
    const Hamming2418 code;
    unsigned accepted = 0;
    for (std::uint32_t data = 0; data <= Hamming2418::data_mask; data += 97) {
        const std::uint32_t word = code.encode(data);
        for (unsigned first = 0; first < 24; ++first) {
            for (unsigned second = first + 1; second < 24; ++second) {
                accepted += code.decode(word ^ (1U << first) ^ (1U << second)).has_value();
            }
        }
    }
    CHECK(accepted == 0);
}

TEST_CASE("The bits above the 24 of a triplet are not read", "[teletext][coding]")
{
    const Hamming2418 code;
    const auto plain = code.decode(code.encode(0x2ABCD));
    const auto noisy = code.decode(code.encode(0x2ABCD) | 0xFF000000U);
    CHECK(qvn::testing::present(plain) == 0x2ABCDU);
    CHECK(qvn::testing::present(noisy) == 0x2ABCDU);
    CHECK((code.encode(0xFFFFFFFFU) >> 24) == 0);
}

TEST_CASE("A character is sent with a parity bit that makes the byte odd, and an even byte is refused", "[teletext][coding]")
{
    const OddParity parity;
    unsigned wrong = 0;
    for (unsigned character = 0; character < 128; ++character) {
        const std::uint8_t word = parity.encode(static_cast<std::uint8_t>(character));
        const auto back = parity.decode(word);
        wrong += std::popcount(word) % 2 == 0;
        wrong += !back.has_value() || *back != character;
        wrong += parity.decode(static_cast<std::uint8_t>(word ^ 1U)).has_value();
    }
    CHECK(wrong == 0);
    CHECK(parity.encode(0x20) == 0x20);
    CHECK(parity.encode(0x41) == 0xC1);
    CHECK(parity.encode(0xFF) == parity.encode(0x7F));
}
