#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "adapters/tsduck/descriptor_table.hpp"
#include "adapters/tsduck/stream_component_reader.hpp"
#include "application/diagnostics.hpp"
#include "application/silent_diagnostics.hpp"
#include "domain/event_details.hpp"

namespace qvn::adapters {

/// @brief Collects what the descriptors of one event say, whatever their order.
struct EventFacts {
    /// @brief The title and short description of a short event descriptor.
    struct ShortEvent {
        /// @brief The language of the title and the description.
        domain::LanguageCode language;
        /// @brief The title in UTF-8.
        std::string title;
        /// @brief The short description in UTF-8.
        std::string description;
    };
    /// @brief One piece of the long description, from one extended event descriptor.
    struct ExtendedPiece {
        /// @brief The number of the descriptor in the series of one event.
        std::uint8_t number;
        /// @brief The language of the piece.
        domain::LanguageCode language;
        /// @brief The text of the piece in UTF-8.
        std::string text;
    };

    /// @brief The first short event descriptor that was whole.
    std::optional<ShortEvent> short_event;
    /// @brief The extended event pieces, in descriptor order.
    std::vector<ExtendedPiece> extended;
    /// @brief The genres of every content descriptor.
    std::vector<domain::ContentNibble> content;
    /// @brief The ratings of every parental rating descriptor.
    std::vector<domain::ParentalRating> ratings;
    /// @brief The streams of every component descriptor.
    std::vector<domain::EventComponent> components;
    /// @brief The CRID of the series, from the first content identifier descriptor that gives one inline.
    std::string series_crid;
    /// @brief The CRID of the episode, likewise.
    std::string episode_crid;
    /// @brief The entries or descriptors a handler left out because they were short or outside what it reads.
    std::size_t skipped = 0;
    /// @brief The bytes left at the end of a descriptor that did not make a whole entry, counted once for each descriptor.
    std::size_t truncated = 0;
};

/// @brief Turns the bytes of broadcast text into UTF-8.
using TextDecoder = std::function<std::string(std::span<const std::uint8_t>)>;

/// @brief What a reader of event descriptors needs besides the bytes.
struct EventContext {
    /// @brief Turns broadcast text into UTF-8.
    const TextDecoder& decode;
    /// @brief Takes the line written for each entry that is left out.
    application::Diagnostics& diagnostics;
};

/// @brief Reads the body of one kind of event descriptor into the facts of its event.
using EventDescriptorHandler = DescriptorReader<EventFacts, EventContext>;

/// @brief What the descriptors of one event came to.
struct EventReading {
    /// @brief The title, empty when no short event descriptor was whole.
    std::string title;
    /// @brief The short description, empty likewise.
    std::string description;
    /// @brief Everything else the descriptors say.
    domain::EventDetails details;
    /// @brief The entries or descriptors that were left out.
    std::size_t skipped = 0;
    /// @brief The descriptors that ended inside an entry.
    std::size_t truncated = 0;
};

/// @brief Reads the descriptors of an event with one handler per descriptor tag.
class EventDescriptorReader final {
public:
    /// @brief Makes a reader.
    /// @param decode Turns broadcast text into UTF-8; it outlives the reader's use.
    explicit EventDescriptorReader(TextDecoder decode);

    /// @brief Makes a reader that writes what it leaves out to a sink.
    /// @param decode Turns broadcast text into UTF-8; it outlives the reader's use.
    /// @param diagnostics Takes the lines; it outlives the reader.
    EventDescriptorReader(TextDecoder decode, application::Diagnostics& diagnostics);
    /// @brief Destroys the reader.
    ~EventDescriptorReader();
    EventDescriptorReader(const EventDescriptorReader&) = delete;
    EventDescriptorReader& operator=(const EventDescriptorReader&) = delete;

    /// @brief Reads the descriptor loop of one event.
    /// @param descriptors The descriptors of the loop.
    /// @return The title, the descriptions and the details. The long description joins the extended event pieces of one
    /// language, the short event's when it has one, from the first piece to the last that follows without a gap.
    [[nodiscard]] EventReading read(std::span<const DescriptorView> descriptors) const;

    /// @brief Lists the tags a handler answers to.
    /// @return The tags, each once, in table order.
    [[nodiscard]] std::vector<std::uint8_t> handled_tags() const;

private:
    class Table;
    application::SilentDiagnostics quiet_;
    application::Diagnostics& diagnostics_;
    TextDecoder decode_;
    std::unique_ptr<Table> table_;
};

} // namespace qvn::adapters
