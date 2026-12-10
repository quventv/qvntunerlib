#include "host/file_guide_persistence.hpp"

#include <format>
#include <utility>

#include "host/snapshot_files.hpp"

namespace qvn::host {

using application::GuideEvent;

FileGuidePersistence::FileGuidePersistence(const std::filesystem::path& directory, std::shared_ptr<spdlog::logger> logger, SnapshotWriter writer,
    GuideSnapshotLimits limits)
    : path_(directory / "guide.json"), log_(std::move(logger), "Guide"), writer_(std::move(writer)), limits_(limits), codec_(limits_)
{
    SnapshotFiles().clear_leftovers(path_, log_);
}

std::vector<GuideEvent> FileGuidePersistence::load() noexcept
{
    try {
        const std::scoped_lock lock(mutex_);
        auto read = SnapshotFiles().read(path_, limits_.bytes);
        if (!read) { log_.warn_once(code_of(read.error())); return {}; }
        if (!*read) {
            log_.debug("no snapshot was found");
            return {};
        }
        if (auto events = codec_.restored(std::move(**read), log_)) {
            log_.info(std::format("{} events were read", events->size()));
            return std::move(*events);
        }
        log_.warn_once(SnapshotFiles().set_aside(path_) ? "is malformed or unsupported; kept aside" : "is malformed or unsupported; could not keep it aside");
    } catch (...) {
        // An operational failure does not make the stored contents malformed.
        log_.note_handled();
        log_.warn_once("could not be read; kept in place");
    }
    return {};
}

std::expected<void, application::GuideSaveFailure> FileGuidePersistence::save(std::span<const GuideEvent> events, std::chrono::sys_seconds saved) noexcept
{
    try {
        const std::scoped_lock lock(mutex_);
        if (events.size() > limits_.events) { return std::unexpected(application::GuideSaveFailure::too_large); }
        const auto [contents, omitted] = codec_.counted(events, saved);
        if (contents.size() > limits_.bytes) {
            log_.warn_once("is above its limit of bytes and was not written");
            log_.debug(std::format("{} of {} events did not fit the limit of bytes", omitted, events.size()));
            return std::unexpected(application::GuideSaveFailure::too_large);
        }
        SnapshotFiles().make_folder(path_);
        const auto stored = writer_ ? writer_(path_, contents) : AtomicSnapshotFile(path_).replace(contents);
        if (!stored) {
            log_.warn_once(stored.error().replaced ? "was replaced, but could not be flushed" : "could not be written");
            return std::unexpected(stored.error().replaced ? application::GuideSaveFailure::not_flushed : application::GuideSaveFailure::not_written);
        }
        log_.debug(std::format("{} events were written", events.size()));
        return {};
    } catch (...) {
        log_.note_handled();
        return std::unexpected(application::GuideSaveFailure::not_prepared);
    }
}

} // namespace qvn::host
