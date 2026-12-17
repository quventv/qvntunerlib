#include "delivery/hdhomerun_discovery.hpp"

#include <algorithm>
#include <array>

namespace qvn::delivery {

namespace {

/// @brief The kind of a discovery request.
constexpr std::uint16_t discover_request = 0x0002;
/// @brief The kind of the reply to a discovery request.
constexpr std::uint16_t discover_reply = 0x0003;
/// @brief The tag that names the type of device asked for.
constexpr std::uint8_t tag_device_type = 0x01;
/// @brief The tag that names the identifier of the device asked for.
constexpr std::uint8_t tag_device_id = 0x02;
/// @brief The tag that names several types of device asked for.
constexpr std::uint8_t tag_multi_type = 0x2D;
/// @brief The most bytes of a request.
constexpr std::size_t maximum_request = 1460;
/// @brief The tag that holds the number of tuners in a reply.
constexpr std::uint8_t tag_tuner_count = 0x10;
/// @brief The tag that holds the address of the device in a reply.
constexpr std::uint8_t tag_base_url = 0x2A;
/// @brief The type of a tuner device.
constexpr std::uint32_t tuner_device_type = 0x00000001;
/// @brief The type or the identifier that matches any.
constexpr std::uint32_t wildcard = 0xFFFFFFFF;
/// @brief The bytes of the header of a datagram: its kind and the length of its payload.
constexpr std::size_t header_length = 4;
/// @brief The bytes of the checksum that ends a datagram.
constexpr std::size_t checksum_length = 4;

/// @brief The table of the CRC-32 the protocol uses.
constexpr std::array<std::uint32_t, 256> checksum_table = [] {
    std::array<std::uint32_t, 256> table{};
    for (std::uint32_t index = 0; index < table.size(); ++index) {
        std::uint32_t value = index;
        for (int bit = 0; bit < 8; ++bit) {
            value = (value & 1u) != 0 ? 0xEDB88320u ^ (value >> 1) : value >> 1;
        }
        table[index] = value;
    }
    return table;
}();

/// @brief Computes the CRC-32 of some bytes.
/// @param bytes The bytes.
/// @return The checksum.
std::uint32_t checksum(std::span<const std::uint8_t> bytes) noexcept
{
    std::uint32_t crc = 0xFFFFFFFFu;
    for (const std::uint8_t value : bytes) {
        crc = checksum_table[(crc ^ value) & 0xFFu] ^ (crc >> 8);
    }
    return ~crc;
}

/// @brief Reads four bytes as a number, most significant first.
/// @param four The bytes.
/// @return The number.
std::uint32_t big_endian(std::span<const std::uint8_t> four) noexcept
{
    return (std::uint32_t{four[0]} << 24) | (std::uint32_t{four[1]} << 16) | (std::uint32_t{four[2]} << 8) | four[3];
}

/// @brief Appends a number as four bytes, most significant first.
/// @param out The bytes written so far.
/// @param value The number.
void put_big_endian(std::vector<std::uint8_t>& out, std::uint32_t value)
{
    out.insert(out.end(), {static_cast<std::uint8_t>(value >> 24), static_cast<std::uint8_t>(value >> 16),
                              static_cast<std::uint8_t>(value >> 8), static_cast<std::uint8_t>(value)});
}

/// @brief One tag of a request: its identifier, its value, and the bytes it took, its header included.
struct Tag {
    std::uint8_t id;
    std::span<const std::uint8_t> value;
    std::size_t size;
};

/// @brief Checks the frame of a request and gives its tags.
/// @param datagram The datagram.
/// @return The tags, or nothing when the size, the kind or the checksum is wrong.
std::optional<std::span<const std::uint8_t>> payload_of(std::span<const std::uint8_t> datagram) noexcept
{
    if (datagram.size() > maximum_request || datagram.size() < header_length + checksum_length || ((datagram[0] << 8) | datagram[1]) != discover_request) {
        return std::nullopt;
    }
    const std::size_t payload_length = (std::size_t{datagram[2]} << 8) | datagram[3];
    if (datagram.size() != header_length + payload_length + checksum_length) { return std::nullopt; }
    const auto sent = datagram.subspan(header_length + payload_length);
    const std::uint32_t little_endian = std::uint32_t{sent[0]} | (std::uint32_t{sent[1]} << 8) | (std::uint32_t{sent[2]} << 16)
        | (std::uint32_t{sent[3]} << 24);
    if (little_endian != checksum(datagram.first(header_length + payload_length))) { return std::nullopt; }
    return datagram.subspan(header_length, payload_length);
}

/// @brief Reads the tag at the start of the tags.
/// @param tags Two bytes or more.
/// @return The tag, or nothing when its length runs past what is left.
std::optional<Tag> next_tag(std::span<const std::uint8_t> tags) noexcept
{
    std::size_t length = tags[1];
    std::size_t consumed = 2;
    if ((length & 0x80u) != 0) {
        if (tags.size() < 3) { return std::nullopt; }
        length = (length & 0x7Fu) | (std::size_t{tags[2]} << 7);
        consumed = 3;
    }
    if (tags.size() < consumed + length) { return std::nullopt; }
    return Tag{tags[0], tags.subspan(consumed, length), consumed + length};
}

/// @brief What the tags of a request say about whom it asks: a kind of device and, maybe, one device.
class DiscoveryRequest final {
public:
    /// @brief Takes one tag into account.
    /// @param tag The tag.
    /// @return `false` when the tag is repeated or has a length it may not have.
    bool take(const Tag& tag) noexcept
    {
        if (tag.id == tag_device_type || tag.id == tag_multi_type) { return take_types(tag); }
        if (tag.id == tag_device_id) { return take_id(tag); }
        return true;
    }

    /// @brief Tells whether the request asks for a tuner and for this device or any.
    /// @param own The identifier of the device.
    /// @return True when it does.
    [[nodiscard]] bool is_for(std::uint32_t own) const noexcept { return has_type_ && matches_type_ && (device_id_ == wildcard || device_id_ == own); }

private:
    /// @brief Takes a tag that names types of device.
    /// @param tag The tag.
    /// @return `false` when the tag is repeated or has a length it may not have.
    bool take_types(const Tag& tag) noexcept
    {
        const auto length = tag.value.size();
        if (has_type_ || length == 0 || length % 4 != 0 || (tag.id == tag_device_type && length != 4)) { return false; }
        has_type_ = true;
        for (std::size_t offset = 0; offset < length; offset += 4) {
            const auto type = big_endian(tag.value.subspan(offset, 4));
            matches_type_ = matches_type_ || type == wildcard || type == tuner_device_type;
        }
        return true;
    }

    /// @brief Takes the tag that names a device.
    /// @param tag The tag.
    /// @return `false` when the tag is repeated or has a length it may not have.
    bool take_id(const Tag& tag) noexcept
    {
        if (has_id_ || tag.value.size() != 4) { return false; }
        has_id_ = true;
        device_id_ = big_endian(tag.value);
        return true;
    }

    /// @brief Whether a tag named types.
    bool has_type_ = false;
    /// @brief Whether one of the types is a tuner or the wildcard.
    bool matches_type_ = false;
    /// @brief Whether a tag named a device.
    bool has_id_ = false;
    /// @brief The device asked for, or the wildcard.
    std::uint32_t device_id_ = wildcard;
};

} // namespace

HdHomeRunDiscovery::HdHomeRunDiscovery(std::uint32_t device_id, std::uint8_t tuner_count) noexcept
    : device_id_(device_id), tuner_count_(tuner_count)
{
}

bool HdHomeRunDiscovery::answers(std::span<const std::uint8_t> datagram) const noexcept
{
    auto tags = payload_of(datagram);
    if (!tags) { return false; }
    DiscoveryRequest request;
    while (tags->size() >= 2) {
        const auto tag = next_tag(*tags);
        if (!tag || !request.take(*tag)) { return false; }
        *tags = tags->subspan(tag->size);
    }
    // Refuse an incomplete trailing tag.
    return tags->empty() && request.is_for(device_id_);
}

std::optional<std::vector<std::uint8_t>> HdHomeRunDiscovery::reply(std::string_view base_url) const
{
    const bool plain = std::ranges::all_of(base_url, [](char each) { return each > 0x20 && each < 0x7F; });
    if (base_url.empty() || base_url.size() > longest_base_url || !plain) {
        return std::nullopt;
    }

    std::vector<std::uint8_t> payload{tag_device_type, 4};
    put_big_endian(payload, tuner_device_type);
    payload.insert(payload.end(), {tag_device_id, 4});
    put_big_endian(payload, device_id_);
    payload.insert(payload.end(), {tag_tuner_count, 1, tuner_count_});
    payload.insert(payload.end(), {tag_base_url, static_cast<std::uint8_t>(base_url.size())});
    payload.insert(payload.end(), base_url.begin(), base_url.end());

    std::vector<std::uint8_t> datagram{static_cast<std::uint8_t>(discover_reply >> 8), static_cast<std::uint8_t>(discover_reply),
        static_cast<std::uint8_t>(payload.size() >> 8), static_cast<std::uint8_t>(payload.size())};
    datagram.insert(datagram.end(), payload.begin(), payload.end());
    const std::uint32_t crc = checksum(datagram);
    datagram.insert(datagram.end(), {static_cast<std::uint8_t>(crc), static_cast<std::uint8_t>(crc >> 8),
                                        static_cast<std::uint8_t>(crc >> 16), static_cast<std::uint8_t>(crc >> 24)});
    return datagram;
}

} // namespace qvn::delivery
