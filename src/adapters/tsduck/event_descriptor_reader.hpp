#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "adapters/tsduck/stream_component_reader.hpp"
#include "domain/event_details.hpp"

namespace qvn::adapters {

/// @brief Collects what the descriptors of one event say, whatever their order.
struct EventFacts {
    /// @brief The title and short description of a short event descriptor.
    struct ShortEvent {
        domain::LanguageCode language;
        std::string title;
        std::string description;
    };
    /// @brief One piece of the long description, from one extended event descriptor.
    struct ExtendedPiece {
        std::uint8_t number;
        domain::LanguageCode language;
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
};

/// @brief Turns the bytes of broadcast text into UTF-8.
using TextDecoder = std::function<std::string(std::span<const std::uint8_t>)>;

/// @brief Reads the body of one kind of event descriptor into the facts of its event.
class EventDescriptorHandler {
public:
    virtual ~EventDescriptorHandler() = default;

    /// @brief Gets the tag this handler answers to.
    /// @return The descriptor tag.
    [[nodiscard]] virtual std::uint8_t tag() const noexcept = 0;

    /// @brief Reads a descriptor body; a body that is short or inconsistent adds nothing.
    /// @param body The bytes after the length.
    /// @param decode Turns broadcast text into UTF-8.
    /// @param facts The facts to add to.
    virtual void read(std::span<const std::uint8_t> body, const TextDecoder& decode, EventFacts& facts) const = 0;

protected:
    EventDescriptorHandler() = default;
    EventDescriptorHandler(const EventDescriptorHandler&) = default;
    EventDescriptorHandler& operator=(const EventDescriptorHandler&) = default;
};

/// @brief What the descriptors of one event came to.
struct EventReading {
    /// @brief The title, empty when no short event descriptor was whole.
    std::string title;
    /// @brief The short description, empty likewise.
    std::string description;
    /// @brief Everything else the descriptors say.
    domain::EventDetails details;
};

/// @brief Reads the descriptors of an event with one handler per descriptor tag.
class EventDescriptorReader final {
public:
    /// @brief Makes a reader.
    /// @param decode Turns broadcast text into UTF-8; it outlives the reader's use.
    explicit EventDescriptorReader(TextDecoder decode);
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
    TextDecoder decode_;
    std::unique_ptr<Table> table_;
};

} // namespace qvn::adapters
