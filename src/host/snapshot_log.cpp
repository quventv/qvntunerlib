#include "host/snapshot_log.hpp"

#include <stdexcept>
#include <utility>

#include <spdlog/spdlog.h>

#include "application/handled_exception.hpp"

namespace qvn::host {

SnapshotLog::SnapshotLog(std::shared_ptr<spdlog::logger> logger, std::string_view subject)
    : logger_(std::move(logger)), subject_(subject)
{
    if (!logger_) { throw std::invalid_argument("snapshot logger"); }
}

template <std::invocable Step>
void SnapshotLog::guarded(Step&& step) noexcept
{
    try { std::forward<Step>(step)(); }
    catch (...) { lost_.fetch_add(1, std::memory_order_relaxed); }
}

void SnapshotLog::warn_once(std::string_view reason) noexcept
{
    guarded([&] {
        {
            const std::scoped_lock lock(mutex_);
            if (warned_.contains(reason)) { return; }
            if (warned_.size() >= most_reasons) { lost_.fetch_add(1, std::memory_order_relaxed); return; }
            warned_.emplace(reason);
        }
        SPDLOG_LOGGER_WARN(logger_, "{} snapshot {}.", subject_, reason);
    });
}

void SnapshotLog::note_cause(std::string_view cause) noexcept
{
    guarded([&] { SPDLOG_LOGGER_DEBUG(logger_, "{} snapshot cause: {}.", subject_, cause); });
}

void SnapshotLog::note_handled() noexcept
{
    guarded([&] { SPDLOG_LOGGER_DEBUG(logger_, "{} snapshot cause: {}.", subject_, application::HandledException().text()); });
}

void SnapshotLog::debug(std::string_view message) noexcept
{
    guarded([&] { SPDLOG_LOGGER_DEBUG(logger_, "{} snapshot: {}.", subject_, message); });
}

void SnapshotLog::info(std::string_view message) noexcept
{
    guarded([&] { SPDLOG_LOGGER_INFO(logger_, "{} snapshot: {}.", subject_, message); });
}

} // namespace qvn::host
