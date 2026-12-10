#pragma once

#include <algorithm>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <span>
#include <type_traits>
#include <utility>
#include <vector>

namespace qvn::adapters {

/// @brief Names what the descriptors of one thing add up to: a modifiable object that starts empty.
template <typename Facts>
concept DescriptorFacts = std::is_object_v<Facts> && !std::is_const_v<Facts> && std::default_initializable<Facts>;

/// @brief Reads the body of one kind of descriptor into the facts of what it describes.
/// @details The facts are read and written by every reader of one table, so the type is invariant: a reader of the facts of a
/// stream cannot stand where a reader of the facts of an event is wanted, and no conversion between them is offered.
/// @tparam Facts What the descriptors of one thing, a stream or an event, say together; invariant, as above.
/// @tparam Context What a reader needs besides the bytes, each passed by constant reference before the facts.
template <DescriptorFacts Facts, typename... Context>
class DescriptorReader {
public:
    virtual ~DescriptorReader() = default;

    /// @brief Gets the tag this reader answers to.
    /// @return The descriptor tag.
    [[nodiscard]] virtual std::uint8_t tag() const noexcept = 0;

    /// @brief Reads a descriptor body; a body that is short or inconsistent adds nothing but a count of what it skipped.
    /// @param body The bytes after the length.
    /// @param context What the reader needs besides the bytes.
    /// @param facts The facts to add to.
    virtual void read(std::span<const std::uint8_t> body, const Context&... context, Facts& facts) const = 0;

protected:
    DescriptorReader() = default;
    DescriptorReader(const DescriptorReader&) = default;
    DescriptorReader& operator=(const DescriptorReader&) = default;
};

/// @brief Names a reader that a table can look up by tag.
template <typename Reader>
concept TaggedReader = requires(const Reader& reader) {
    { reader.tag() } -> std::convertible_to<std::uint8_t>;
};

/// @brief Holds the readers of a kind of descriptor, one for each tag, and finds the one a tag names.
/// @tparam Reader The readers' base.
template <TaggedReader Reader>
class DescriptorTable final {
public:
    /// @brief Makes a table.
    /// @param readers The readers, which outlive the table; each tag appears once.
    explicit DescriptorTable(std::vector<const Reader*> readers) noexcept : readers_(std::move(readers)) {}

    /// @brief Finds the reader of a tag.
    /// @param tag The tag.
    /// @return The reader, or null when none answers to the tag.
    [[nodiscard]] const Reader* find(std::uint8_t tag) const noexcept
    {
        const auto found = std::ranges::find(readers_, tag, [](const Reader* each) { return each->tag(); });
        return found == readers_.end() ? nullptr : *found;
    }

    /// @brief Lists the tags of the readers.
    /// @return The tags, in table order.
    [[nodiscard]] std::vector<std::uint8_t> tags() const
    {
        std::vector<std::uint8_t> listed;
        listed.reserve(readers_.size());
        for (const auto* reader : readers_) { listed.push_back(reader->tag()); }
        return listed;
    }

private:
    std::vector<const Reader*> readers_;
};

} // namespace qvn::adapters
