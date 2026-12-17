#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "adapters/tsduck/descriptor_table.hpp"
#include "domain/service_component.hpp"

namespace qvn::adapters {

/// @brief Borrows one descriptor of a loop.
struct DescriptorView {
    /// @brief The descriptor tag.
    std::uint8_t tag;
    /// @brief The bytes after the length, borrowed from the caller.
    std::span<const std::uint8_t> body;
};

/// @brief Describes how a descriptor loop split.
struct DescriptorSplit {
    /// @brief The descriptors that fit their loop.
    std::vector<DescriptorView> descriptors;
    /// @brief True when the loop ended inside a descriptor.
    bool truncated = false;
};

/// @brief Splits a descriptor loop into its descriptors.
/// @param loop The loop bytes, tag and length included.
/// @return The descriptors up to the first one that overruns the loop.
[[nodiscard]] DescriptorSplit split_descriptors(std::span<const std::uint8_t> loop);

/// @brief Describes one elementary stream of a programme map.
struct StreamEntry {
    /// @brief The packet identifier.
    std::uint16_t pid;
    /// @brief The stream type of the programme map.
    std::uint8_t stream_type;
    /// @brief The descriptors of the stream's information loop.
    std::span<const DescriptorView> descriptors;
};

/// @brief Collects what a stream's descriptors say, whatever their order.
struct StreamFacts {
    /// @brief One entry of an ISO 639 language descriptor.
    struct Language {
        /// @brief The language.
        domain::LanguageCode code;
        /// @brief What the sound is for.
        domain::AudioPurpose purpose;
    };
    /// @brief One entry of a subtitling descriptor.
    struct Subtitle {
        /// @brief The language.
        domain::LanguageCode code;
        /// @brief How the subtitles are meant to be read.
        domain::SubtitleStyle style;
        /// @brief The composition page.
        std::uint16_t composition_page;
        /// @brief The ancillary page.
        std::uint16_t ancillary_page;
    };
    /// @brief One entry of a teletext descriptor.
    struct Teletext {
        /// @brief The language.
        domain::LanguageCode code;
        /// @brief What the page carries.
        domain::TeletextPurpose purpose;
        /// @brief The page.
        domain::TeletextPage page;
    };

    /// @brief The sound coding a descriptor names, when one does.
    std::optional<domain::AudioCodec> audio;
    /// @brief The language entries, in descriptor order.
    std::vector<Language> languages;
    /// @brief The subtitling entries, in descriptor order.
    std::vector<Subtitle> subtitles;
    /// @brief The teletext entries, in descriptor order.
    std::vector<Teletext> teletext;
    /// @brief True when a conditional access descriptor was read.
    bool conditional_access = false;
    /// @brief The entries a reader left out because they were outside what it reads (a type, a purpose, a digit).
    std::size_t skipped = 0;
    /// @brief The bytes left at the end of a descriptor that did not make a whole entry, counted once for each descriptor.
    std::size_t truncated = 0;
};

/// @brief Reads the body of one kind of descriptor into the facts of its stream.
using StreamDescriptorReader = DescriptorReader<StreamFacts>;

/// @brief What the components of one stream and its descriptors came to.
struct StreamReading {
    /// @brief The components, one or more per stream.
    std::vector<std::shared_ptr<const domain::ServiceComponent>> components;
    /// @brief True when a conditional access descriptor sits in the stream's loop.
    bool conditional_access = false;
    /// @brief The entries of its descriptors that were left out.
    std::size_t skipped = 0;
    /// @brief The descriptors that ended inside an entry.
    std::size_t truncated = 0;
};

/// @brief Turns the streams of a programme map into components, with one reader per descriptor tag.
class StreamComponentReader final {
public:
    /// @brief Makes the reader with its table of descriptor readers.
    StreamComponentReader();
    /// @brief Destroys the reader.
    ~StreamComponentReader();
    StreamComponentReader(const StreamComponentReader&) = delete;
    StreamComponentReader& operator=(const StreamComponentReader&) = delete;

    /// @brief Reads one stream.
    /// @param stream The stream as its programme map announces it.
    /// @return The components it carries; a stream no kind claims comes out as one data component.
    [[nodiscard]] StreamReading read(const StreamEntry& stream) const;

    /// @brief Tells whether a descriptor loop holds a conditional access descriptor.
    /// @param descriptors The loop, such as the programme information loop.
    /// @return True when one is present and well formed.
    [[nodiscard]] bool announces_conditional_access(std::span<const DescriptorView> descriptors) const;

    /// @brief Lists the tags a reader answers to.
    /// @return The tags, each once, in table order.
    [[nodiscard]] std::vector<std::uint8_t> handled_tags() const;

private:
    class Table;

    /// @brief Reads every descriptor of a loop that a reader answers to.
    /// @param descriptors The loop.
    /// @return What the descriptors said.
    [[nodiscard]] StreamFacts facts_of(std::span<const DescriptorView> descriptors) const;

    std::unique_ptr<Table> table_;
};

} // namespace qvn::adapters
