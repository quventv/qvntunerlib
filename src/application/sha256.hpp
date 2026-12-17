#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <span>

namespace qvn::application {

/// @brief Computes the SHA-256 digest of a sequence of bytes, as FIPS 180-4 defines it.
/// @details The library uses it to tell whether the bytes of an image changed, as a validator of caches; it is no guarantee of security
/// and no part of the public interface. Bytes are given in any number of pieces, in order, and the digest is read once.
class Sha256 final {
public:
    /// @brief The bytes of a digest.
    static constexpr std::size_t digest_size = 32;
    /// @brief The bytes the algorithm takes at a time.
    static constexpr std::size_t block_size = 64;

    /// @brief The digest.
    using Digest = std::array<std::byte, digest_size>;

    /// @brief Starts a digest over no bytes.
    constexpr Sha256() noexcept = default;

    /// @brief Adds bytes to the digest.
    /// @param bytes The bytes, in order after those already added.
    /// @pre `finish` was not called.
    constexpr void update(std::span<const std::byte> bytes) noexcept
    {
        length_ += bytes.size();
        while (!bytes.empty()) {
            // A whole block with nothing held is read in place.
            if (held_ == 0 && bytes.size() >= block_size) {
                compress(bytes.first<block_size>());
                bytes = bytes.subspan(block_size);
                continue;
            }
            const auto taken = std::min(bytes.size(), block_size - held_);
            std::ranges::copy(bytes.first(taken), block_.begin() + static_cast<std::ptrdiff_t>(held_));
            held_ += taken;
            bytes = bytes.subspan(taken);
            if (held_ == block_size) {
                compress(block_);
                held_ = 0;
            }
        }
    }

    /// @brief Ends the digest.
    /// @return The 32 bytes of the digest of every byte added; the object is spent and takes no more bytes.
    [[nodiscard]] constexpr Digest finish() noexcept
    {
        const std::uint64_t bits = length_ * 8;
        block_[held_++] = std::byte{0x80};
        if (held_ > block_size - length_field) {
            std::ranges::fill(std::span(block_).subspan(held_), std::byte{0});
            compress(block_);
            held_ = 0;
        }
        std::ranges::fill(std::span(block_).subspan(held_, block_size - length_field - held_), std::byte{0});
        for (std::size_t at = 0; at < length_field; ++at) { block_[block_size - 1 - at] = static_cast<std::byte>(bits >> (8 * at)); }
        compress(block_);
        Digest digest{};
        for (std::size_t word = 0; word < state_.size(); ++word) {
            for (std::size_t at = 0; at < 4; ++at) { digest[word * 4 + at] = static_cast<std::byte>(state_[word] >> (24 - 8 * at)); }
        }
        return digest;
    }

    /// @brief Computes the digest of a whole sequence of bytes.
    /// @param bytes The bytes.
    /// @return The digest.
    [[nodiscard]] static constexpr Digest of(std::span<const std::byte> bytes) noexcept
    {
        Sha256 digest;
        digest.update(bytes);
        return digest.finish();
    }

private:
    /// @brief The bytes of the length at the end of the last block.
    static constexpr std::size_t length_field = 8;

    /// @brief Folds one block into the state.
    /// @param block The 64 bytes of the block.
    constexpr void compress(std::span<const std::byte, block_size> block) noexcept
    {
        std::array<std::uint32_t, 64> words{};
        for (std::size_t at = 0; at < 16; ++at) {
            words[at] = (std::uint32_t{std::to_integer<std::uint8_t>(block[at * 4])} << 24) | (std::uint32_t{std::to_integer<std::uint8_t>(block[at * 4 + 1])} << 16) |
                (std::uint32_t{std::to_integer<std::uint8_t>(block[at * 4 + 2])} << 8) | std::uint32_t{std::to_integer<std::uint8_t>(block[at * 4 + 3])};
        }
        for (std::size_t at = 16; at < words.size(); ++at) {
            const auto earlier = words[at - 15];
            const auto recent = words[at - 2];
            const auto small0 = std::rotr(earlier, 7) ^ std::rotr(earlier, 18) ^ (earlier >> 3);
            const auto small1 = std::rotr(recent, 17) ^ std::rotr(recent, 19) ^ (recent >> 10);
            words[at] = words[at - 16] + small0 + words[at - 7] + small1;
        }
        auto [a, b, c, d, e, f, g, h] = state_;
        for (std::size_t at = 0; at < words.size(); ++at) {
            const auto big1 = std::rotr(e, 6) ^ std::rotr(e, 11) ^ std::rotr(e, 25);
            const auto choice = (e & f) ^ (~e & g);
            const auto first = h + big1 + choice + round_constants[at] + words[at];
            const auto big0 = std::rotr(a, 2) ^ std::rotr(a, 13) ^ std::rotr(a, 22);
            const auto majority = (a & b) ^ (a & c) ^ (b & c);
            const auto second = big0 + majority;
            h = g;
            g = f;
            f = e;
            e = d + first;
            d = c;
            c = b;
            b = a;
            a = first + second;
        }
        state_[0] += a;
        state_[1] += b;
        state_[2] += c;
        state_[3] += d;
        state_[4] += e;
        state_[5] += f;
        state_[6] += g;
        state_[7] += h;
    }

    /// @brief The constants of the rounds: the first 32 bits of the fractional parts of the cube roots of the first 64 primes.
    static constexpr std::array<std::uint32_t, 64> round_constants{
        0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
        0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
        0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
        0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
        0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
        0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
        0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
        0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};

    /// @brief The eight words of the state, which start as the first 32 bits of the fractional parts of the square roots of the first 8 primes.
    std::array<std::uint32_t, 8> state_{0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    /// @brief The bytes of the block being filled.
    std::array<std::byte, block_size> block_{};
    /// @brief The bytes of the block held.
    std::size_t held_ = 0;
    /// @brief The bytes added in all.
    std::uint64_t length_ = 0;
};

} // namespace qvn::application