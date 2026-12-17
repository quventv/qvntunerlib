#pragma once

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

#include "application/diagnostics.hpp"

namespace qvn::testing {

/// @brief Keeps every line a component writes, with its level, so a case can say which lines it expects.
class RecordingDiagnostics final : public application::Diagnostics {
public:
    /// @brief Holds one line.
    struct Line {
        /// @brief How much the line matters.
        application::DiagnosticLevel level;
        /// @brief The constant that names where the line arose.
        std::string site;
        /// @brief The text.
        std::string message;
    };

    /// @brief Sets the lowest level the fixture takes; the others are dropped before they are formatted.
    /// @param level The lowest level taken.
    void take_from(application::DiagnosticLevel level) noexcept { lowest_.store(level); }

    /// @inheritdoc
    [[nodiscard]] bool enabled(application::DiagnosticLevel level) const noexcept override { return level >= lowest_.load(); }

    /// @brief Gets the lines written so far.
    /// @return A copy, in the order they were written.
    [[nodiscard]] std::vector<Line> lines() const
    {
        const std::scoped_lock lock(mutex_);
        return lines_;
    }

    /// @brief Counts the lines of a level.
    /// @param level The level.
    /// @return The number of lines written at it.
    [[nodiscard]] std::size_t count(application::DiagnosticLevel level) const
    {
        const std::scoped_lock lock(mutex_);
        return static_cast<std::size_t>(std::ranges::count(lines_, level, &Line::level));
    }

    /// @brief Counts the lines of a level and a site.
    /// @param level The level.
    /// @param site The site.
    /// @return The number of lines written at the level from the site.
    [[nodiscard]] std::size_t count(application::DiagnosticLevel level, std::string_view site) const
    {
        const std::scoped_lock lock(mutex_);
        return static_cast<std::size_t>(std::ranges::count_if(lines_, [&](const Line& each) { return each.level == level && each.site == site; }));
    }

    /// @brief Finds the text of the last line of a site.
    /// @param site The site.
    /// @return The text, or an empty string when the site wrote nothing.
    [[nodiscard]] std::string last_message(std::string_view site) const
    {
        const std::scoped_lock lock(mutex_);
        const auto found = std::ranges::find_last_if(lines_, [&](const Line& each) { return each.site == site; });
        return found.empty() ? std::string() : found.front().message;
    }

    /// @brief Forgets the lines written and the count of those it could not keep.
    void clear()
    {
        const std::scoped_lock lock(mutex_);
        lines_.clear();
        dropped_.store(0);
    }

    /// @brief Gets how many lines the fixture could not keep.
    /// @return The count; a case that expects every line checks it is zero.
    [[nodiscard]] std::size_t dropped() const noexcept { return dropped_.load(); }

protected:
    /// @inheritdoc
    void write(application::DiagnosticLevel level, std::string_view site, std::string_view message) noexcept override
    {
        try {
            const std::scoped_lock lock(mutex_);
            lines_.push_back({level, std::string(site), std::string(message)});
        } catch (...) {
            dropped_.fetch_add(1);
        }
    }

private:
    /// @brief Guards the lines.
    mutable std::mutex mutex_;
    /// @brief The lines written.
    std::vector<Line> lines_;
    /// @brief How many lines could not be kept.
    std::atomic<std::size_t> dropped_{0};
    /// @brief The lowest level taken.
    std::atomic<application::DiagnosticLevel> lowest_{application::DiagnosticLevel::trace};
};

} // namespace qvn::testing
