#include "host/guide_keeper.hpp"

#include <utility>

#include "domain/contract.hpp"
#include "host/file_guide_persistence.hpp"

namespace qvn::host {

namespace {

/// @brief Takes the hold on the session after the precondition on it and on the logger holds.
/// @param session The session.
/// @param log The logger.
/// @return The hold.
qvntuner::SessionAccess::Hold held_of(const qvntuner::Session& session, const std::shared_ptr<spdlog::logger>& log)
{
    QVN_EXPECTS(log != nullptr);
    const auto held = qvntuner::SessionAccess().hold(session);
    QVN_EXPECTS(held.has_value());
    return *held;
}

/// @brief Makes the store of the guide.
/// @param held The hold on the session.
/// @param log Receives the lines of the store.
/// @param options The options of the keeper.
/// @return A file store, or one that keeps nothing when no data folder is given.
[[nodiscard]] std::unique_ptr<application::GuidePersistence> persistence_of(const qvntuner::SessionAccess::Hold& held,
    const std::shared_ptr<spdlog::logger>& log, const GuideKeeper::Options& options)
{
    if (options.data.empty()) { return std::make_unique<application::DisabledGuidePersistence>(); }
    return std::make_unique<FileGuidePersistence>(options.data, log, FileGuidePersistence::SnapshotWriter{},
        GuideSnapshotLimits{.events = held.roles->events.capacity()});
}

} // namespace

GuideKeeper::GuideKeeper(const qvntuner::Session& session, const std::shared_ptr<spdlog::logger>& log, const Options& options)
    : held_(held_of(session, log)), options_(options), persistence_(persistence_of(held_, log, options)),
      checkpoint_(held_.roles->events, *persistence_, held_.roles->wall, *held_.roles->diagnostics), restored_(checkpoint_.restore())
{
}

void GuideKeeper::start_saving()
{
    if (options_.data.empty() || saver_) { return; }
    saver_.emplace(checkpoint_, held_.roles->clock, *held_.roles->diagnostics, options_.save_interval);
}

} // namespace qvn::host