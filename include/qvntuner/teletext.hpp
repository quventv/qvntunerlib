#pragma once

/// @file
/// @brief Defines the teletext of a channel: the address of a page, the page, the list of what a channel has sent and the events that follow it.

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "qvntuner/error.hpp"
#include "qvntuner/export.hpp"

namespace qvntuner {

/// @brief Names the page of a teletext magazine: a magazine from 1 to 8 and a page number from 0x00 to 0xFF.
/// @details The label of an address is the magazine digit and two hexadecimal digits, as a viewer types it and as the HTTP interface writes
/// it: `100`, `8a5`. The digits of the page number are hexadecimal, so `1ff` is an address and `900` is none.
class QVNTUNER_API TeletextAddress {
public:
    /// @brief The most a page number holds.
    static constexpr std::uint8_t last_page = 0xFF;

    /// @brief Makes an address from its two parts.
    /// @param magazine The magazine, from 1 to 8.
    /// @param page The page number within the magazine, from 0x00 to 0xFF.
    /// @return The address, or nothing for a magazine outside 1 to 8.
    [[nodiscard]] static std::optional<TeletextAddress> from_parts(std::uint8_t magazine, std::uint8_t page) noexcept;

    /// @brief Reads an address from its label.
    /// @param label Three characters: a digit from 1 to 8 and two hexadecimal digits, in either case.
    /// @return The address, or nothing for a text that is not a label.
    [[nodiscard]] static std::optional<TeletextAddress> from_label(std::string_view label) noexcept;

    /// @brief Gets the magazine.
    /// @return The magazine, from 1 to 8.
    [[nodiscard]] std::uint8_t magazine() const noexcept;

    /// @brief Gets the page number within the magazine.
    /// @return The number, from 0x00 to 0xFF.
    [[nodiscard]] std::uint8_t page() const noexcept;

    /// @brief Writes the label of the address.
    /// @return Three characters, the hexadecimal digits in lowercase.
    [[nodiscard]] std::array<char, 3> label() const noexcept;

    /// @brief Compares two addresses.
    /// @param left The first address.
    /// @param right The second address.
    /// @return `true` if both name the same page of the same magazine.
    [[nodiscard]] friend bool operator==(const TeletextAddress& left, const TeletextAddress& right) noexcept = default;

private:
    TeletextAddress(std::uint8_t magazine, std::uint8_t page) noexcept : magazine_(magazine), page_(page) {}

    std::uint8_t magazine_;
    std::uint8_t page_;
};

/// @brief Lists the sub-codes a channel has sent of one page.
struct TeletextPageEntry {
    /// @brief The page.
    TeletextAddress address;
    /// @brief The sub-codes, each of four hexadecimal digits from 0x0000 to 0x3F7F, in the order the channel first sent them.
    std::vector<std::uint16_t> subcodes;
};

/// @brief Lists the pages a channel has sent.
struct TeletextIndex {
    /// @brief The number of changes the channel has stored; it only grows and tells a caller whether anything arrived since it last read.
    std::uint64_t sequence;
    /// @brief The pages, in the order the channel first sent them; at most 512 pages are held, the one stored longest ago given up first.
    std::vector<TeletextPageEntry> pages;
};

/// @brief Names the colours of a teletext page, in the order of the standard.
enum class TeletextColour : std::uint8_t {
    /// @brief Black.
    black,
    /// @brief Red.
    red,
    /// @brief Green.
    green,
    /// @brief Yellow.
    yellow,
    /// @brief Blue.
    blue,
    /// @brief Magenta.
    magenta,
    /// @brief Cyan.
    cyan,
    /// @brief White.
    white,
};

/// @brief Describes how a cell of a teletext page is drawn; the values are those of the `flags` of the HTTP interface and add up.
enum class TeletextCellFlags : std::uint8_t {
    /// @brief The cell is drawn as it is.
    none = 0,
    /// @brief The foreground flashes.
    flashing = 1,
    /// @brief The cell is inside a box, the area a newsflash or a subtitle shows.
    boxed = 2,
    /// @brief The cell is shown as a space until it is revealed.
    concealed = 4,
    /// @brief The character is a block mosaic.
    mosaic = 8,
    /// @brief The mosaic is drawn with a border around each block.
    separated_mosaic = 16,
    /// @brief The cell is the upper half of a double-height character.
    double_height_upper = 32,
    /// @brief The cell is the lower half of a double-height character.
    double_height_lower = 64,
};

/// @brief Combines two sets of cell flags.
/// @param left The first set.
/// @param right The second set.
/// @return The flags of both.
[[nodiscard]] constexpr TeletextCellFlags operator|(TeletextCellFlags left, TeletextCellFlags right) noexcept
{
    return static_cast<TeletextCellFlags>(static_cast<std::uint8_t>(left) | static_cast<std::uint8_t>(right));
}

/// @brief Tells whether a set of cell flags holds one flag.
/// @param flags The set.
/// @param flag The flag to look for.
/// @return `true` if the set holds it.
[[nodiscard]] constexpr bool has(TeletextCellFlags flags, TeletextCellFlags flag) noexcept
{
    return (static_cast<std::uint8_t>(flags) & static_cast<std::uint8_t>(flag)) == static_cast<std::uint8_t>(flag);
}

/// @brief One of the 25 by 40 cells of a teletext page.
struct TeletextCell {
    /// @brief The character as a Unicode code point, a space where nothing is shown; a mosaic is its sextant character.
    char32_t character = U' ';
    /// @brief The combining mark that goes with the character, or zero.
    char32_t combining = 0;
    /// @brief The colour of the character.
    TeletextColour foreground = TeletextColour::white;
    /// @brief The colour behind the character.
    TeletextColour background = TeletextColour::black;
    /// @brief How the cell is drawn.
    TeletextCellFlags flags = TeletextCellFlags::none;
};

/// @brief The control bits of the header of a teletext page.
struct TeletextHeaderFlags {
    /// @brief The packets of an earlier transmission of the page are to be erased.
    bool erase = false;
    /// @brief The page is a newsflash.
    bool newsflash = false;
    /// @brief The page is a subtitle.
    bool subtitle = false;
    /// @brief The data of row 0 is not displayed.
    bool suppress_header = false;
    /// @brief The page changed since its last transmission.
    bool update = false;
    /// @brief The page is not in the numerical order of a sequence.
    bool interrupted = false;
    /// @brief The data of rows 1 to 24 is not displayed.
    bool inhibit_display = false;
    /// @brief The service is in serial mode.
    bool serial = false;
};

/// @brief A decoded teletext page: its address, its sub-code, its header and its grid of cells.
/// @details The decoder reads levels 1 and 1.5 of the European teletext standard; objects, redefinable characters and non-Latin sets are not read.
struct TeletextPage {
    /// @brief The number of rows of a page; row 0 is the header.
    static constexpr std::size_t rows = 25;
    /// @brief The number of columns of a page.
    static constexpr std::size_t columns = 40;

    /// @brief The page.
    TeletextAddress address;
    /// @brief The sub-code, from 0x0000 to 0x3F7F.
    std::uint16_t subcode;
    /// @brief The 90 kHz time stamp of the packet that carried the page, or nothing when it had none.
    std::optional<std::uint64_t> pts;
    /// @brief The control bits of the header.
    TeletextHeaderFlags flags;
    /// @brief The national option designation, from 0 to 7.
    std::uint8_t national_option;
    /// @brief The cells, row by row.
    std::array<std::array<TeletextCell, columns>, rows> cells;
};

/// @brief Asks for a TeletextPageStored event each time the channel stores a page.
struct TeletextPageChanges {};

/// @brief Asks for the subtitles of one page.
struct TeletextSubtitleCues {
    /// @brief The page that carries the subtitles, as the programme map of the channel names it.
    TeletextAddress address;
};

/// @brief What a subscription to the teletext of a channel asks for.
/// @details A variant, so that a third kind is a change every caller that visits it is told of by its compiler.
using TeletextFeed = std::variant<TeletextPageChanges, TeletextSubtitleCues>;

/// @brief Says that a page of the channel was stored.
struct TeletextPageStored {
    /// @brief The page.
    TeletextAddress address;
    /// @brief The sub-code.
    std::uint16_t subcode;
    /// @brief The sequence the change got, as `TeletextIndex::sequence` counts.
    std::uint64_t sequence;
};

/// @brief Gives one subtitle of the page a subscription asked for.
struct TeletextCueShown {
    /// @brief When the subtitle starts, in 90 kHz ticks of the time stamps of the stream.
    std::uint64_t start_ticks;
    /// @brief How long it is shown, in 90 kHz ticks.
    std::uint64_t duration_ticks;
    /// @brief The lines of text, in UTF-8, none empty.
    std::vector<std::string> lines;
};

/// @brief Says that changes were lost because the subscriber fell behind; the pages are still in the channel.
struct TeletextMissed {};

/// @brief Names why the teletext of a channel ended for a subscriber.
enum class TeletextEndReason {
    /// @brief The channel was lost: the tuner left or the session was destroyed.
    source_ended,
    /// @brief The stream of the channel fell behind and was cut off.
    too_slow,
    /// @brief The channel sent nothing for longer than the patience of the session.
    silent,
    /// @brief The session of the channel was stopped.
    stopped,
    /// @brief Reading or decoding failed.
    failed,
};

/// @brief Says that the teletext of the channel ended; it is the last event of a subscription.
struct TeletextEnded {
    /// @brief Why it ended.
    TeletextEndReason reason;
};

/// @brief What a subscription to teletext delivers.
using TeletextEvent = std::variant<TeletextPageStored, TeletextCueShown, TeletextMissed, TeletextEnded>;

/// @brief Receives the events of a subscription to the teletext of one channel.
/// @details The library calls `deliver` from a thread of its own, one event after another and never at the same time with itself, in the
/// order the events happened. It does not hold a lock of the session while it does, so an implementation may call the functions of the
/// session. It must return quickly: a subscriber that falls behind by more than the queue of 64 events loses the oldest and is told with
/// `TeletextMissed`. `TeletextEnded` is delivered last, once.
class TeletextSink {
public:
    /// @brief Destroys the sink.
    virtual ~TeletextSink() = default;

    /// @brief Receives one event.
    /// @param event The event, valid during the call.
    virtual void deliver(const TeletextEvent& event) noexcept = 0;

protected:
    /// @brief Only a derived class makes a sink.
    TeletextSink() = default;
    /// @brief Makes a sink as a copy of another, for a derived class.
    /// @param other The sink to copy.
    TeletextSink(const TeletextSink& other) = default;
    /// @brief Copies another sink into this one, for a derived class.
    /// @param other The sink to copy.
    /// @return This sink.
    TeletextSink& operator=(const TeletextSink& other) = default;
};

/// @brief A subscription to the teletext of one channel; destroying it ends the delivery and lets the channel go once nobody else uses it.
/// @details A subscription is moved, never copied. Destroying one from its own sink is allowed and takes effect when `deliver` returns;
/// from another thread the destruction waits for the delivery in progress. After it, the sink is not called again.
class QVNTUNER_API TeletextSubscription {
public:
    /// @brief Takes over another subscription, which is left empty and may only be destroyed or assigned to.
    /// @param other The subscription to take from.
    TeletextSubscription(TeletextSubscription&& other) noexcept;
    /// @brief Takes over another subscription after ending the one this holds.
    /// @param other The subscription to take from, which is left empty.
    /// @return This subscription.
    TeletextSubscription& operator=(TeletextSubscription&& other) noexcept;
    /// @brief Refuses a copy: a subscription is the one holder of its delivery.
    /// @param other The subscription.
    TeletextSubscription(const TeletextSubscription& other) = delete;
    /// @brief Refuses a copy: a subscription is the one holder of its delivery.
    /// @param other The subscription.
    /// @return Nothing; the function is deleted.
    TeletextSubscription& operator=(const TeletextSubscription& other) = delete;
    /// @brief Ends the delivery.
    ~TeletextSubscription();

private:
    struct State;
    friend class SessionAccess;
    explicit TeletextSubscription(std::unique_ptr<State> state) noexcept;

    std::unique_ptr<State> state_;
};

} // namespace qvntuner
