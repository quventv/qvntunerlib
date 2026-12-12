#pragma once

#include <atomic>
#include <cstdint>
#include <format>
#include <string_view>
#include <type_traits>
#include <utility>

namespace qvn::application {

/// @brief Names how much a diagnostic line matters.
enum class DiagnosticLevel {
    /// @brief The finest detail, one line for each step.
    trace,
    /// @brief A decision or a detail of use when diagnosing.
    debug,
    /// @brief A step in the life of a component.
    info,
    /// @brief Something went wrong and was recovered from.
    warning,
    /// @brief Something went wrong and was not recovered from.
    error,
};

/// @brief Gets the lowercase name of a level.
/// @param level The level.
/// @return The name, with static storage.
[[nodiscard]] constexpr std::string_view name_of(DiagnosticLevel level) noexcept
{
    switch (level) {
    case DiagnosticLevel::trace: return "trace";
    case DiagnosticLevel::debug: return "debug";
    case DiagnosticLevel::info: return "info";
    case DiagnosticLevel::warning: return "warning";
    case DiagnosticLevel::error: return "error";
    }
    std::unreachable();
}

/// @brief Takes the lines a component writes about what it does, at five levels.
/// @details A site is a constant that names where the line arose, so a sink can cap the repeats of one site; a message
/// holds no file path, no channel name and nothing that names a person. A call never throws: a line that cannot be
/// formatted or delivered is counted in `lost` and dropped. A line of a level the port does not take costs one call to
/// `enabled` and is never formatted, so a component may write a line for every packet.
class Diagnostics {
public:
    /// @brief Destroys the port.
    virtual ~Diagnostics() = default;

    Diagnostics(const Diagnostics&) = delete;
    Diagnostics& operator=(const Diagnostics&) = delete;

    /// @brief Writes a line of the finest detail.
    /// @tparam Arguments The types of the values the message holds.
    /// @param site The constant that names where the line arose.
    /// @param format The message, in the format of `std::format`.
    /// @param arguments The values.
    template <typename... Arguments>
        requires (std::formattable<std::remove_cvref_t<Arguments>, char> && ...)
    void trace(std::string_view site, std::format_string<Arguments...> format, Arguments&&... arguments) noexcept
    {
        say(DiagnosticLevel::trace, site, format, std::forward<Arguments>(arguments)...);
    }

    /// @brief Writes a line about a decision or a detail of use.
    /// @tparam Arguments The types of the values the message holds.
    /// @param site The constant that names where the line arose.
    /// @param format The message, in the format of `std::format`.
    /// @param arguments The values.
    template <typename... Arguments>
        requires (std::formattable<std::remove_cvref_t<Arguments>, char> && ...)
    void debug(std::string_view site, std::format_string<Arguments...> format, Arguments&&... arguments) noexcept
    {
        say(DiagnosticLevel::debug, site, format, std::forward<Arguments>(arguments)...);
    }

    /// @brief Writes a line about a step in the life of a component.
    /// @tparam Arguments The types of the values the message holds.
    /// @param site The constant that names where the line arose.
    /// @param format The message, in the format of `std::format`.
    /// @param arguments The values.
    template <typename... Arguments>
        requires (std::formattable<std::remove_cvref_t<Arguments>, char> && ...)
    void info(std::string_view site, std::format_string<Arguments...> format, Arguments&&... arguments) noexcept
    {
        say(DiagnosticLevel::info, site, format, std::forward<Arguments>(arguments)...);
    }

    /// @brief Writes a line about something that went wrong and was recovered from.
    /// @tparam Arguments The types of the values the message holds.
    /// @param site The constant that names where the line arose.
    /// @param format The message, in the format of `std::format`.
    /// @param arguments The values.
    template <typename... Arguments>
        requires (std::formattable<std::remove_cvref_t<Arguments>, char> && ...)
    void warning(std::string_view site, std::format_string<Arguments...> format, Arguments&&... arguments) noexcept
    {
        say(DiagnosticLevel::warning, site, format, std::forward<Arguments>(arguments)...);
    }

    /// @brief Writes a line about something that went wrong and was not recovered from.
    /// @tparam Arguments The types of the values the message holds.
    /// @param site The constant that names where the line arose.
    /// @param format The message, in the format of `std::format`.
    /// @param arguments The values.
    template <typename... Arguments>
        requires (std::formattable<std::remove_cvref_t<Arguments>, char> && ...)
    void error(std::string_view site, std::format_string<Arguments...> format, Arguments&&... arguments) noexcept
    {
        say(DiagnosticLevel::error, site, format, std::forward<Arguments>(arguments)...);
    }

    /// @brief Writes a line at a level chosen when the call runs.
    /// @tparam Arguments The types of the values the message holds.
    /// @param level The level of the line.
    /// @param site The constant that names where the line arose.
    /// @param format The message, in the format of `std::format`.
    /// @param arguments The values.
    template <typename... Arguments>
        requires (std::formattable<std::remove_cvref_t<Arguments>, char> && ...)
    void say(DiagnosticLevel level, std::string_view site, std::format_string<Arguments...> format, Arguments&&... arguments) noexcept
    {
        if (!enabled(level)) { return; }
        try {
            const auto message = std::format(format, std::forward<Arguments>(arguments)...);
            write(level, site, message);
        } catch (...) {
            lost_.fetch_add(1, std::memory_order_relaxed);
        }
    }

    /// @brief Tells whether a line of a level is taken.
    /// @param level The level.
    /// @return `true` if a line of the level would be delivered; `false` if it would be dropped before it is formatted.
    [[nodiscard]] virtual bool enabled(DiagnosticLevel level) const noexcept = 0;

    /// @brief Gets how many lines were lost to a failure of formatting.
    /// @return The count since the port was made.
    [[nodiscard]] std::uint64_t lost() const noexcept { return lost_.load(std::memory_order_relaxed); }

protected:
    /// @brief Makes the base of a port.
    Diagnostics() = default;

    /// @brief Delivers one formatted line.
    /// @param level How much the line matters.
    /// @param site The constant that names where the line arose.
    /// @param message The text.
    virtual void write(DiagnosticLevel level, std::string_view site, std::string_view message) noexcept = 0;

private:
    std::atomic<std::uint64_t> lost_{0};
};

} // namespace qvn::application
