#include "cabi/teletext_sink.hpp"

#include <cstddef>
#include <memory>
#include <new>
#include <utility>
#include <variant>

#include "cabi/teletext_records.hpp"

namespace qvn::cabi {

namespace {

/// @brief Gets the `QVN_TELETEXT_END_*` value of a reason.
/// @param reason The reason.
/// @return The constant.
uint32_t end_code_of(qvntuner::TeletextEndReason reason) noexcept
{
    switch (reason) {
    case qvntuner::TeletextEndReason::source_ended: return QVN_TELETEXT_END_SOURCE_ENDED;
    case qvntuner::TeletextEndReason::too_slow: return QVN_TELETEXT_END_TOO_SLOW;
    case qvntuner::TeletextEndReason::silent: return QVN_TELETEXT_END_SILENT;
    case qvntuner::TeletextEndReason::stopped: return QVN_TELETEXT_END_STOPPED;
    case qvntuner::TeletextEndReason::failed: return QVN_TELETEXT_END_FAILED;
    }
    std::unreachable();
}

/// @brief Fills the record of an event from its body, one overload for each alternative.
class Filling final {
public:
    /// @brief Makes the filler of a record.
    /// @param record The record, which receives the body.
    explicit Filling(qvn_teletext_event& record) noexcept : record_(record) {}

    /// @brief Fills the record for a page that was stored.
    /// @param stored The body.
    void operator()(const qvntuner::TeletextPageStored& stored) const noexcept
    {
        record_.kind = QVN_TELETEXT_EVENT_PAGE_STORED;
        record_.address = TeletextRecords::number_of(stored.address);
        record_.subcode = stored.subcode;
        record_.sequence = stored.change;
    }

    /// @brief Fills the record for a cue; the lines are set by the caller.
    /// @param cue The body.
    void operator()(const qvntuner::TeletextCueShown& cue) const noexcept
    {
        record_.kind = QVN_TELETEXT_EVENT_CUE;
        record_.line_count = static_cast<uint32_t>(cue.lines.size());
        record_.start_ticks = cue.start_ticks;
        record_.duration_ticks = cue.duration_ticks;
    }

    /// @brief Fills the record for events that were lost.
    /// @param missed The body.
    void operator()(const qvntuner::TeletextMissed& missed) const noexcept
    {
        record_.kind = QVN_TELETEXT_EVENT_MISSED;
        record_.missed = missed.missed;
    }

    /// @brief Fills the record for the end of the subscription.
    /// @param ended The body.
    void operator()(const qvntuner::TeletextEnded& ended) const noexcept
    {
        record_.kind = QVN_TELETEXT_EVENT_ENDED;
        record_.end_reason = end_code_of(ended.reason);
    }

private:
    /// @brief The record that receives the body.
    qvn_teletext_event& record_;
};

} // namespace

void TeletextCallbackSink::deliver(const qvntuner::TeletextEvent& event) noexcept
{
    qvn_teletext_event record{};
    record.struct_size = sizeof(record);
    record.event_sequence = event.sequence;
    std::visit(Filling(record), event.body);
    std::unique_ptr<const char*[]> lines;
    if (const auto* cue = std::get_if<qvntuner::TeletextCueShown>(&event.body)) {
        lines.reset(new (std::nothrow) const char*[cue->lines.size() + 1]);
        if (!lines) {
            if (log_) { log_->write(qvntuner::LogSink::Level::warning, "A teletext cue could not be allocated and was told as missed."); }
            // The cue is told as lost.
            qvn_teletext_event lost{};
            lost.struct_size = sizeof(lost);
            lost.kind = QVN_TELETEXT_EVENT_MISSED;
            lost.event_sequence = event.sequence;
            lost.missed = 1;
            function_(user_, &lost);
            return;
        }
        for (std::size_t at = 0; at < cue->lines.size(); ++at) { lines[at] = cue->lines[at].c_str(); }
        lines[cue->lines.size()] = nullptr;
        record.lines = lines.get();
    }
    function_(user_, &record);
}

} // namespace qvn::cabi
