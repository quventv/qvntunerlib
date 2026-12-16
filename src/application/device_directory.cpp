#include "application/device_directory.hpp"

#include <algorithm>
#include <utility>

namespace qvn::application {

namespace {

constexpr std::size_t no_position = static_cast<std::size_t>(-1);

// Picks the status that shows more activity.
[[nodiscard]] constexpr DeviceStatus busier(DeviceStatus left, DeviceStatus right) noexcept
{
    constexpr auto rank = [](DeviceStatus status) {
        switch (status) {
        case DeviceStatus::ready: return 0;
        case DeviceStatus::tuning: return 1;
        case DeviceStatus::locked: return 2;
        case DeviceStatus::removed:
        case DeviceStatus::error: return 3;
        }
        return 3;
    };
    return rank(right) > rank(left) ? right : left;
}

} // namespace

std::vector<DeviceView> DeviceDirectory::describe(const std::vector<DeviceRoster::Entry>& entries) const
{
    std::vector<DeviceStatus> status(entries.size(), DeviceStatus::ready);
    for (std::size_t at = 0; at < entries.size(); ++at) {
        if (!entries[at].present) { status[at] = DeviceStatus::removed; }
    }
    const auto slots = sharing_.view();
    tuner_ordinals_.assign(slots.size(), std::nullopt);
    for (std::size_t tuner = 0; tuner < slots.size(); ++tuner) {
        const auto position = inventory_.device_of_tuner(tuner, listed_);
        const auto ordinal = position ? roster_.ordinal_of(*position) : std::nullopt;
        if (!ordinal || *ordinal >= entries.size()) { continue; }
        tuner_ordinals_[tuner] = ordinal;
        if (!slots[tuner].multiplex && !slots[tuner].reservation) { continue; }
        const auto reading = signal_.read(tuner);
        status[*ordinal] = busier(status[*ordinal], reading && reading->locked ? DeviceStatus::locked : DeviceStatus::tuning);
    }
    for (std::size_t tuner = 0; tuner < tuner_ordinals_.size() && tuner < tuner_failed_.size(); ++tuner) {
        const auto ordinal = tuner_ordinals_[tuner];
        if (ordinal && tuner_failed_[tuner] && status[*ordinal] == DeviceStatus::ready) { status[*ordinal] = DeviceStatus::error; }
    }
    std::vector<DeviceView> views;
    views.reserve(entries.size());
    for (std::size_t at = 0; at < entries.size(); ++at) { views.push_back(DeviceView{entries[at].device, status[at]}); }
    return views;
}

std::expected<std::vector<DeviceView>, TunerError> DeviceDirectory::list() const
{
    const std::scoped_lock listing(listing_);
    auto listed = inventory_.list();
    const std::scoped_lock lock(mutex_);
    if (!listed) {
        listing_failed(listed.error());
        return std::unexpected(listed.error());
    }
    adopt(std::move(*listed));
    return describe(roster_.entries());
}

std::expected<LocatedDevice, LocateRefusal> DeviceDirectory::locate(std::size_t ordinal) const
{
    const std::scoped_lock listing(listing_);
    auto listed = inventory_.list();
    const std::scoped_lock lock(mutex_);
    if (!listed) {
        listing_failed(listed.error());
        return std::unexpected(LocateRefusal{LocateRefusal::Kind::inventory_failed, listed.error()});
    }
    adopt(std::move(*listed));
    const auto entries = roster_.entries();
    if (ordinal >= entries.size()) { return std::unexpected(LocateRefusal{LocateRefusal::Kind::unknown_device, TunerError::failed}); }
    if (!entries[ordinal].present) { return std::unexpected(LocateRefusal{LocateRefusal::Kind::gone, TunerError::gone}); }
    std::size_t position = no_position;
    for (std::size_t at = 0; at < listed_.size(); ++at) {
        if (roster_.ordinal_of(at) == ordinal) { position = at; }
    }
    if (position == no_position) { return std::unexpected(LocateRefusal{LocateRefusal::Kind::gone, TunerError::gone}); }
    auto views = describe(entries);
    return LocatedDevice{std::move(views[ordinal]), position};
}

void DeviceDirectory::listing_failed(TunerError reason) const
{
    if (diagnostics_ != nullptr) {
        diagnostics_->say(failed_at_ ? DiagnosticLevel::debug : DiagnosticLevel::warning, "devices.listing",
            "The tuner devices of this machine could not be listed: {}.", code_of(reason));
    }
    failed_at_ = clock_.now();
}

void DeviceDirectory::adopt(std::vector<TunerDevice> listed) const
{
    if (diagnostics_ != nullptr) {
        if (failed_at_) { diagnostics_->info("devices.listing", "The tuner devices of this machine are listed again."); }
        if (!listed_once_) { diagnostics_->info("devices.listing", "{} tuner devices are listed on this machine.", listed.size()); }
    }
    failed_at_.reset();
    const bool listed_before = listed_once_;
    for (const auto& update : roster_.merge(listed)) {
        if (listed_before && diagnostics_ != nullptr) {
            if (update.change == DeviceRoster::Change::added) { diagnostics_->info("devices.change", "Tuner device {} is connected.", update.ordinal); }
            else { diagnostics_->warning("devices.change", "Tuner device {} is no longer connected.", update.ordinal); }
        }
        if (!listed_before || update.change != DeviceRoster::Change::added) { continue; }
        // A returning device drops failures noted while away.
        for (std::size_t tuner = 0; tuner < tuner_failed_.size(); ++tuner) {
            const auto ordinal = tuner < tuner_ordinals_.size() ? tuner_ordinals_[tuner] : std::nullopt;
            if (!ordinal || *ordinal == update.ordinal) { tuner_failed_[tuner] = false; }
        }
    }
    listed_ = std::move(listed);
    listed_once_ = true;
    listed_at_ = clock_.now();
}

std::optional<std::size_t> DeviceDirectory::ordinal_of_tuner(std::size_t tuner) const
{
    const auto known = [this, tuner] { return tuner < tuner_ordinals_.size() ? tuner_ordinals_[tuner] : std::nullopt; };
    {
        const std::scoped_lock lock(mutex_);
        const auto now = clock_.now();
        // A listing stays fresh for a while.
        const bool fresh = listed_once_ && now - listed_at_ < fresh_for;
        const bool paced = failed_at_ && now - *failed_at_ < retry_after;
        if (fresh || paced) { return known(); }
    }
    static_cast<void>(list());
    const std::scoped_lock lock(mutex_);
    return known();
}

void DeviceDirectory::note_failure(std::size_t tuner)
{
    const std::scoped_lock lock(mutex_);
    if (tuner < tuner_failed_.size()) { tuner_failed_[tuner] = true; }
}

void DeviceDirectory::note_success(std::size_t tuner)
{
    const std::scoped_lock lock(mutex_);
    if (tuner < tuner_failed_.size()) { tuner_failed_[tuner] = false; }
}

} // namespace qvn::application
