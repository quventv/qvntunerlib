#pragma once

#include <cstddef>
#include <memory>
#include <mutex>
#include <set>
#include <shared_mutex>
#include <spdlog/spdlog.h>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

#include "application/diagnostics.hpp"
#include "application/log_failure_reporter.hpp"

namespace qvn::adapters {

/// @brief Writes the diagnostics of a component to an spdlog logger as `site: message` lines.
/// @details The level of a line is the level of the logger it goes to, and a line the logger does not take is not formatted.
/// The logger receives each site as the file name of a source location, which holds a pointer: the sites are kept in a set
/// this object owns, so the pointers live as long as the object. A logger that queues its lines must be drained before the
/// object is destroyed. A line the logger refuses by throwing is counted on the reporter and never leaves the port.
class SpdlogDiagnostics final : public application::Diagnostics {
public:
    /// @brief The most distinct sites kept; a line of a later site is written under one shared site, so a message
    /// passed as a site by mistake cannot make the set grow without end.
    static constexpr std::size_t maximum_sites = 1024;

    /// @brief The site a line is written under once the set is full.
    static constexpr std::string_view overflow_site = "diagnostics.overflow";

    /// @brief The line the logger is told, since a site names no source line.
    static constexpr int source_line = 1;
    /// @brief The function the logger is told, since a site names no function.
    static constexpr const char* source_function = "Diagnostics";

    /// @brief Makes the port of a logger.
    /// @param logger Takes the lines.
    /// @param failures Counts the lines the logger refused.
    /// @exception std::invalid_argument The logger or the reporter is null.
    SpdlogDiagnostics(std::shared_ptr<spdlog::logger> logger, std::shared_ptr<application::LogFailureReporter> failures)
        : logger_(std::move(logger)), failures_(std::move(failures))
    {
        if (!logger_ || !failures_) { throw std::invalid_argument("diagnostics dependencies"); }
    }

    /// @inheritdoc
    [[nodiscard]] bool enabled(application::DiagnosticLevel level) const noexcept override { return logger_->should_log(level_of(level)); }

    /// @brief Writes one line without asking whether the level is enabled, as a composing port that decided it already.
    /// @param level The level.
    /// @param site The place the line comes from.
    /// @param message The text.
    void record(application::DiagnosticLevel level, std::string_view site, std::string_view message) noexcept
    {
        try {
            const spdlog::source_loc source(kept(site), source_line, source_function);
            logger_->log(source, level_of(level), "{}: {}", site, message);
        } catch (...) {
            failures_->record();
        }
    }

protected:
    /// @inheritdoc
    void write(application::DiagnosticLevel level, std::string_view site, std::string_view message) noexcept override
    {
        record(level, site, message);
    }

private:
    /// @brief Gets the level of the logger a level of the port stands for.
    /// @param level The level.
    /// @return The level of the logger.
    [[nodiscard]] static spdlog::level::level_enum level_of(application::DiagnosticLevel level) noexcept
    {
        switch (level) {
        case application::DiagnosticLevel::trace: return spdlog::level::trace;
        case application::DiagnosticLevel::debug: return spdlog::level::debug;
        case application::DiagnosticLevel::info: return spdlog::level::info;
        case application::DiagnosticLevel::warning: return spdlog::level::warn;
        case application::DiagnosticLevel::error: return spdlog::level::err;
        }
        std::unreachable();
    }

    /// @brief Gets the stored copy of a site.
    /// @param site The site.
    /// @return A pointer to a terminated copy that lives as long as this object; the shared overflow site when the set is full.
    /// @exception std::bad_alloc The copy could not be made.
    [[nodiscard]] const char* kept(std::string_view site)
    {
        {
            const std::shared_lock lock(mutex_);
            if (const auto found = sites_.find(site); found != sites_.end()) { return found->c_str(); }
        }
        const std::unique_lock lock(mutex_);
        if (const auto found = sites_.find(site); found != sites_.end()) { return found->c_str(); }
        const auto stored = sites_.size() < maximum_sites ? site : overflow_site;
        return sites_.emplace(stored).first->c_str();
    }

    std::shared_ptr<spdlog::logger> logger_;
    std::shared_ptr<application::LogFailureReporter> failures_;
    mutable std::shared_mutex mutex_;
    std::set<std::string, std::less<>> sites_;
};

} // namespace qvn::adapters