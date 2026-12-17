#pragma once

#include <algorithm>
#include <cstddef>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

namespace qvn::application {

/// @brief One line of a table text that holds something: its number and its fields.
struct TableLine {
    /// @brief The number of the line in the text, counted from 1.
    std::size_t number;
    /// @brief The blank-separated fields of the line, viewing the text.
    std::vector<std::string_view> fields;
};

/// @brief Walks a table text one line at a time.
/// @details A `#` starts a comment that ends with its line. A line with no field left is skipped, but still counts for the numbers.
/// The fields are separated by spaces, tabs and carriage returns. The text must outlive the walk.
class TableText final {
public:
    /// @brief Starts a walk.
    /// @param text The text, with `\n` or `\r\n` line ends.
    explicit TableText(std::string_view text) noexcept : rest_(text) {}

    /// @brief Takes the next line that holds a field.
    /// @return The line, or nothing at the end of the text.
    [[nodiscard]] std::optional<TableLine> next()
    {
        while (!rest_.empty()) {
            ++number_;
            const auto end = std::min(rest_.find('\n'), rest_.size());
            const auto line = rest_.substr(0, end);
            rest_.remove_prefix(std::min(end + 1, rest_.size()));
            auto fields = fields_of(line.substr(0, line.find('#')));
            if (!fields.empty()) { return TableLine{number_, std::move(fields)}; }
        }
        return std::nullopt;
    }

private:
    /// @brief Splits a line, with its comment already cut, into fields.
    /// @param line The line.
    /// @return The fields, in order; none for a line that holds only blanks.
    [[nodiscard]] static std::vector<std::string_view> fields_of(std::string_view line)
    {
        constexpr std::string_view blanks = " \t\r";
        std::vector<std::string_view> fields;
        for (;;) {
            line.remove_prefix(std::min(line.find_first_not_of(blanks), line.size()));
            if (line.empty()) { return fields; }
            const auto end = std::min(line.find_first_of(blanks), line.size());
            fields.push_back(line.substr(0, end));
            line.remove_prefix(end);
        }
    }

    /// @brief The text not walked yet.
    std::string_view rest_;
    /// @brief The number of the last line taken from the text, counted from 1.
    std::size_t number_ = 0;
};

} // namespace qvn::application