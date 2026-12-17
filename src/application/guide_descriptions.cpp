#include "application/guide_descriptions.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>

#include "application/utf8_scalar.hpp"

namespace qvn::application {

namespace {

/// @brief Classifies the characters of Latin text.
struct LatinScalar final {
    /// @brief Determines whether a scalar is a letter of ASCII, Latin-1 or the Latin Extended blocks up to U+024F.
    /// @param value The scalar.
    /// @return True for a letter.
    [[nodiscard]] static constexpr bool letter(std::uint32_t value) noexcept
    {
        return (value >= 'a' && value <= 'z') || (value >= 'A' && value <= 'Z') || (value >= 0xC0 && value <= 0x24F && value != 0xD7 && value != 0xF7);
    }

    /// @brief Determines whether a scalar is a capital of ASCII or Latin-1.
    /// @param value The scalar.
    /// @return True for a capital.
    [[nodiscard]] static constexpr bool capital(std::uint32_t value) noexcept
    {
        return (value >= 'A' && value <= 'Z') || (value >= 0xC0 && value <= 0xDE && value != 0xD7);
    }
};

/// @brief Reads a text as the runs of letters it holds.
class LetterRuns final {
public:
    /// @brief Initializes the runs of a text.
    /// @param text The text in UTF-8.
    explicit LetterRuns(std::string_view text)
    {
        bool open = false;
        while (!text.empty()) {
            const Utf8Scalar scalar(text);
            const bool letter = scalar.length != 0 && LatinScalar::letter(scalar.value);
            if (letter) {
                if (!open) { runs_.emplace_back(); }
                append(scalar.value);
            }
            open = letter;
            text.remove_prefix(std::max<std::size_t>(scalar.length, 1));
        }
    }

    /// @brief Gets the runs, with the capitals of ASCII and Latin-1 made small.
    /// @return The runs in the order of the text.
    [[nodiscard]] const std::vector<std::string>& all() const noexcept { return runs_; }

private:
    /// @brief Adds a letter to the run being read, in UTF-8 and with a capital of ASCII or Latin-1 made small.
    /// @param value The letter.
    void append(std::uint32_t value)
    {
        if (LatinScalar::capital(value)) { value += 0x20; }
        if (value < 0x80) {
            runs_.back() += static_cast<char>(value);
            return;
        }
        runs_.back() += static_cast<char>(0xC0U | (value >> 6));
        runs_.back() += static_cast<char>(0x80U | (value & 0x3FU));
    }

    /// @brief The runs read so far.
    std::vector<std::string> runs_;
};

/// @brief Answers what stands at the two ends of a text.
class TextEdge final {
public:
    /// @brief Initializes the edges of a text.
    /// @param text The text in UTF-8, which outlives this object.
    explicit constexpr TextEdge(std::string_view text) noexcept : text_(text) {}

    /// @brief Determines whether the text holds only spaces and line breaks.
    /// @return True for an empty text too.
    [[nodiscard]] constexpr bool blank() const noexcept { return text_.find_first_not_of(" \n") == std::string_view::npos; }

    /// @brief Determines whether the text holds anything besides spaces and punctuation of ASCII, Latin-1 or U+2000 to U+206F.
    /// @return True when some other character, or a byte that is not UTF-8, is present.
    [[nodiscard]] constexpr bool says_something() const noexcept
    {
        for (std::string_view left = text_; !left.empty();) {
            const Utf8Scalar scalar(left);
            if (scalar.length == 0 || LatinScalar::letter(scalar.value)) { return true; }
            if (scalar.length == 1 && digit(left.front())) { return true; }
            if (scalar.value > 0x24F && (scalar.value < 0x2000 || scalar.value > 0x206F)) { return true; }
            left.remove_prefix(scalar.length);
        }
        return false;
    }

    /// @brief Determines whether the first character is a letter.
    /// @return True for a letter.
    [[nodiscard]] constexpr bool starts_with_letter() const noexcept { return LatinScalar::letter(Utf8Scalar(text_).value); }

    /// @brief Determines whether the first character is a capital.
    /// @return True for a capital.
    [[nodiscard]] constexpr bool starts_with_capital() const noexcept { return LatinScalar::capital(Utf8Scalar(text_).value); }

    /// @brief Determines whether the first character is a decimal digit.
    /// @return True for a digit.
    [[nodiscard]] constexpr bool starts_with_digit() const noexcept { return !text_.empty() && digit(text_.front()); }

    /// @brief Determines whether the last character is a decimal digit.
    /// @return True for a digit.
    [[nodiscard]] constexpr bool ends_with_digit() const noexcept { return !text_.empty() && digit(text_.back()); }

    /// @brief Determines whether the last character is a letter.
    /// @return True for a letter.
    [[nodiscard]] constexpr bool ends_with_letter() const noexcept { return LatinScalar::letter(last()); }

    /// @brief Determines whether the text ends with a full stop, a question or exclamation mark or an ellipsis.
    /// @return True when a sentence ends there.
    [[nodiscard]] constexpr bool ends_sentence() const noexcept
    {
        return !text_.empty() && (std::string_view(".!?").contains(text_.back()) || text_.ends_with("\xE2\x80\xA6"));
    }

    /// @brief Determines whether the text begins with the mark that closes a sentence.
    /// @return True for a full stop, a question or exclamation mark or an ellipsis.
    [[nodiscard]] constexpr bool starts_with_closing_mark() const noexcept
    {
        return !text_.empty() && (std::string_view(".!?").contains(text_.front()) || text_.starts_with("\xE2\x80\xA6"));
    }

    /// @brief Determines whether the text begins with an apostrophe.
    /// @return True for the ASCII or the typographic apostrophe.
    [[nodiscard]] constexpr bool starts_with_apostrophe() const noexcept
    {
        return text_.starts_with('\'') || text_.starts_with("\xE2\x80\x99");
    }

    /// @brief Determines whether the text ends with the apostrophe of an elision.
    /// @return True when a letter precedes the last apostrophe and no single quotation is left open before it.
    [[nodiscard]] constexpr bool ends_with_elision() const noexcept
    {
        const std::size_t size = text_.ends_with('\'') ? 1 : text_.ends_with("\xE2\x80\x99") ? 3 : 0;
        if (size == 0) { return false; }
        const TextEdge before(text_.substr(0, text_.size() - size));
        return before.ends_with_letter() && !before.leaves_a_quotation_open();
    }

    /// @brief Determines whether the text ends with a hyphen that follows a letter.
    /// @return True for such a hyphen.
    [[nodiscard]] constexpr bool ends_with_hyphenated_letter() const noexcept
    {
        return text_.ends_with('-') && TextEdge(text_.substr(0, text_.size() - 1)).ends_with_letter();
    }

    /// @brief Determines whether the text begins with a hyphen that a letter follows.
    /// @return True for such a hyphen.
    [[nodiscard]] constexpr bool starts_with_hyphenated_letter() const noexcept
    {
        return text_.starts_with('-') && TextEdge(text_.substr(1)).starts_with_letter();
    }

private:
    /// @brief Determines whether a byte is a decimal digit.
    /// @param unit The byte.
    /// @return True for a digit.
    [[nodiscard]] static constexpr bool digit(char unit) noexcept { return unit >= '0' && unit <= '9'; }

    /// @brief Determines whether a single quotation opens in the text and does not close.
    /// @return True when an opening quote has no closing one.
    [[nodiscard]] constexpr bool leaves_a_quotation_open() const noexcept
    {
        int open = 0;
        for (std::size_t at = 0; at < text_.size(); ++at) {
            const std::string_view here = text_.substr(at);
            const std::size_t size = here.starts_with('\'') ? 1 : here.starts_with("\xE2\x80\x99") ? 3 : 0;
            if (here.starts_with("\xE2\x80\x98") || (size == 1 && (at == 0 || std::string_view(" (").contains(text_[at - 1])))) {
                ++open;
            } else if (size != 0 && open > 0 && !TextEdge(here.substr(size)).starts_with_letter()) {
                --open;
            }
        }
        return open > 0;
    }

    /// @brief Gets the last character of the text.
    /// @return The scalar, or zero for an empty or malformed end.
    [[nodiscard]] constexpr std::uint32_t last() const noexcept
    {
        std::size_t from = text_.size();
        while (from != 0) {
            --from;
            if ((static_cast<unsigned char>(text_[from]) >> 6) != 0x2) { return Utf8Scalar(text_.substr(from)).value; }
        }
        return 0;
    }

    /// @brief The text, which outlives this object.
    std::string_view text_;
};

/// @brief Determines whether the short description and the title of an event filled their descriptor.
/// @param event The event.
/// @return True when what follows may be the rest of the same text.
bool filled(const GuideEvent& event) noexcept
{
    // The descriptor holds 250 bytes.
    constexpr std::size_t least_filled = 236;
    return event.title.size() + event.description.size() >= least_filled;
}

/// @brief Determines whether the extended description of an event begins with the whole short one.
/// @param event The event.
/// @return True when the short description adds nothing.
bool repeated(const GuideEvent& event) noexcept
{
    const std::string_view brief = event.description;
    const std::string_view extended = event.details.extended_description;
    if (!extended.starts_with(brief)) { return false; }
    return filled(event) || !TextEdge(extended.substr(brief.size())).starts_with_letter();
}

} // namespace

GuideDescriptions::GuideDescriptions(std::span<const GuideEvent* const> events, Diagnostics& diagnostics) : diagnostics_(diagnostics)
{
    for (const GuideEvent* event : events) { learn(*event); }
}

void GuideDescriptions::learn(const GuideEvent& event)
{
    const LetterRuns title(event.title);
    words_.insert(title.all().begin(), title.all().end());
    const std::string_view brief = event.description;
    const std::string_view extended = event.details.extended_description;
    const bool cut = filled(event) && !TextEdge(extended).blank() && !repeated(event);
    // Halves of a cut word are no evidence.
    const LetterRuns before(brief);
    const std::size_t broken_end = cut && TextEdge(brief).ends_with_letter() ? 1 : 0;
    words_.insert(before.all().begin(), before.all().end() - static_cast<std::ptrdiff_t>(broken_end));
    const LetterRuns after(extended);
    const std::size_t broken_start = cut && TextEdge(extended).starts_with_letter() ? 1 : 0;
    words_.insert(after.all().begin() + static_cast<std::ptrdiff_t>(broken_start), after.all().end());
}

std::string GuideDescriptions::of(const GuideEvent& event)
{
    const std::string& brief = event.description;
    const std::string& extended = event.details.extended_description;
    const TextEdge second(extended);
    if (!TextEdge(brief).says_something()) {
        if (second.says_something()) { return extended; }
        ++tally_.without;
        return {};
    }
    if (second.blank() || (!second.says_something() && !filled(event))) { return brief; }
    if (repeated(event)) { return extended; }
    return joined(event);
}

std::string GuideDescriptions::joined(const GuideEvent& event)
{
    const std::string_view separator = between(event);
    if (filled(event)) {
        ++tally_.rejoined;
        tally_.spaced += separator == " " ? 1 : 0;
        diagnostics_.trace("guide.description", "Event {} of service {}: a text cut after {} bytes was joined with {}.", event.event,
            event.service.value(), event.description.size(), separator == " " ? "a space" : separator.empty() ? "nothing" : "a line break");
    }
    std::string text(event.description);
    text += separator;
    text += event.details.extended_description;
    return text;
}

std::string_view GuideDescriptions::between(const GuideEvent& event) const
{
    const std::string_view brief = event.description;
    const std::string_view extended = event.details.extended_description;
    if (std::string_view(" \n").contains(brief.back()) || std::string_view(" \n,;:)").contains(extended.front())) { return ""; }
    return filled(event) ? at_cut(brief, extended) : "\n";
}

std::string_view GuideDescriptions::at_cut(std::string_view brief, std::string_view extended) const
{
    const TextEdge left(brief);
    const TextEdge right(extended);
    if (right.starts_with_closing_mark()) { return ""; }
    if (left.ends_sentence()) { return "\n"; }
    if (left.ends_with_elision() || (left.ends_with_digit() && right.starts_with_digit())) { return ""; }
    if (left.ends_with_letter() && (right.starts_with_apostrophe() || right.starts_with_hyphenated_letter())) { return ""; }
    if (left.ends_with_hyphenated_letter() && right.starts_with_letter()) { return ""; }
    if (left.ends_with_letter() && right.starts_with_letter()) { return between_letters(brief, extended); }
    return " ";
}

std::string_view GuideDescriptions::between_letters(std::string_view brief, std::string_view extended) const
{
    if (TextEdge(extended).starts_with_capital()) { return " "; }
    const LetterRuns before(brief);
    const LetterRuns after(extended);
    const std::string& left = before.all().back();
    const std::string& right = after.all().front();
    if (knows(left + right)) { return ""; }
    // Only vowels stand as one-letter words.
    constexpr std::array<std::string_view, 6> vowels{"a", "e", "i", "o", "u", "\xC3\xA8"};
    if (knows(left) && (left.size() > 1 || std::ranges::contains(vowels, left))) { return " "; }
    constexpr std::size_t telling_length = 4;
    // A word ending in a vowel rarely lacks one more.
    const bool vowel_alone = left.size() >= telling_length && std::string_view("aeiou").contains(left.back()) && std::ranges::contains(vowels, right);
    return vowel_alone || (knows(right) && right.size() >= telling_length) ? " " : "";
}

} // namespace qvn::application
