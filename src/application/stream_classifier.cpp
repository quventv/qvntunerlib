#include "application/stream_classifier.hpp"

#include <algorithm>
#include <array>
#include <cstddef>

namespace qvn::application {

namespace {

/// @brief One stream type and the class it stands for; a private stream is classed by its descriptors.
struct TypeEntry {
    std::uint8_t type;
    ComponentClass kind;
    bool by_descriptors;
};

/// @brief One descriptor tag that classes a private stream.
struct TagEntry {
    std::uint8_t tag;
    ComponentClass kind;
};

constexpr std::array<TypeEntry, 21> types{{
    {0x01, ComponentClass::video, false},
    {0x02, ComponentClass::video, false},
    {0x03, ComponentClass::audio, false},
    {0x04, ComponentClass::audio, false},
    {0x06, StreamClassifier::unlisted, true},
    {0x0F, ComponentClass::audio, false},
    {0x10, ComponentClass::video, false},
    {0x11, ComponentClass::audio, false},
    {0x1B, ComponentClass::video, false},
    {0x1C, ComponentClass::audio, false},
    {0x20, ComponentClass::video, false},
    {0x21, ComponentClass::video, false},
    {0x24, ComponentClass::video, false},
    {0x32, ComponentClass::video, false},
    {0x33, ComponentClass::video, false},
    {0x42, ComponentClass::video, false},
    {0x81, ComponentClass::audio, false},
    {0x82, ComponentClass::audio, false},
    {0x85, ComponentClass::audio, false},
    {0x86, ComponentClass::audio, false},
    {0x87, ComponentClass::audio, false},
}};

constexpr std::array<TagEntry, 7> tags{{
    {0x46, ComponentClass::teletext},
    {0x56, ComponentClass::teletext},
    {0x59, ComponentClass::subtitle},
    {0x6A, ComponentClass::audio},
    {0x7A, ComponentClass::audio},
    {0x7B, ComponentClass::audio},
    {0x7C, ComponentClass::audio},
}};

static_assert(std::ranges::is_sorted(types, {}, &TypeEntry::type), "The stream types are searched, so they stay in order.");
static_assert(std::ranges::adjacent_find(types, {}, &TypeEntry::type) == types.end(), "A stream type has one entry.");
static_assert(std::ranges::is_sorted(tags, {}, &TagEntry::tag), "The descriptor tags are searched, so they stay in order.");
static_assert(std::ranges::adjacent_find(tags, {}, &TagEntry::tag) == tags.end(), "A descriptor tag has one entry.");

const TypeEntry* find_type(std::uint8_t type) noexcept
{
    const auto found = std::ranges::lower_bound(types, type, {}, &TypeEntry::type);
    return found != types.end() && found->type == type ? &*found : nullptr;
}

} // namespace

bool StreamClassifier::names(std::uint8_t stream_type) const noexcept
{
    return find_type(stream_type) != nullptr;
}

ComponentClass StreamClassifier::of(std::uint8_t stream_type, std::span<const std::uint8_t> descriptors) const noexcept
{
    const auto* entry = find_type(stream_type);
    if (entry == nullptr) { return unlisted; }
    if (!entry->by_descriptors) { return entry->kind; }
    for (std::size_t at = 0; at + 2 <= descriptors.size(); at += 2 + static_cast<std::size_t>(descriptors[at + 1])) {
        if (at + 2 + static_cast<std::size_t>(descriptors[at + 1]) > descriptors.size()) { break; }
        const auto found = std::ranges::lower_bound(tags, descriptors[at], {}, &TagEntry::tag);
        if (found != tags.end() && found->tag == descriptors[at]) { return found->kind; }
    }
    return entry->kind;
}

} // namespace qvn::application