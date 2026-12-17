#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <expected>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <stdexcept>
#include <thread>
#include <utility>
#include <vector>

#include "../support/eventually.hpp"
#include "application/teletext/teletext_sessions.hpp"

namespace qvn::testing {

using namespace std::chrono_literals;
using application::ChannelOpenError;
using application::ChannelStream;
using application::ChannelStreams;
using application::StreamEnd;
using application::teletext::TeletextPidSource;
using application::teletext::TeletextSession;
using application::teletext::TeletextSessionLimits;
using application::teletext::SilentSessionObserver;
using application::teletext::TeletextSessionReport;
/// @brief A sequence of bytes.
using Bytes = std::vector<std::uint8_t>;

/// @brief The packet identifier the fixture channels carry teletext on.
inline constexpr std::uint16_t teletext_pid = 0x0150;

/// @brief Holds what a scripted stream will give, shared between the stream and the test.
struct StreamState {
    /// @brief One thing the stream gives: bytes, or an end.
    struct Item {
        /// @brief Whether the item ends the stream.
        bool ends;
        /// @brief The bytes, when the item does not end the stream.
        Bytes bytes;
        /// @brief The reason the stream ends, when the item ends it.
        StreamEnd reason;
    };

    /// @brief Scripts bytes for the stream to give.
    /// @param bytes The bytes.
    void push(Bytes bytes)
    {
        {
            const std::scoped_lock lock(mutex);
            script.push_back({false, std::move(bytes), StreamEnd::idle});
        }
        changed.notify_all();
    }

    /// @brief Scripts the end of the stream.
    /// @param reason The reason.
    void end(StreamEnd reason)
    {
        {
            const std::scoped_lock lock(mutex);
            script.push_back({true, {}, reason});
        }
        changed.notify_all();
    }

    /// @brief Guards the script.
    std::mutex mutex;
    /// @brief Signals a new item of the script.
    std::condition_variable changed;
    /// @brief The items the stream gives, in order.
    std::deque<Item> script;
    /// @brief What the stream says its programme map lists; nothing until the map is read.
    std::vector<application::ListedComponent> listed;
    /// @brief Whether the stream still exists.
    std::atomic<bool> alive{true};
    /// @brief Makes the reads throw.
    std::atomic<bool> fail_read{false};
    /// @brief How many reads were made.
    std::atomic<unsigned> reads{0};
};

/// @brief A stream that gives what its state scripts.
class ScriptedStream final : public ChannelStream {
public:
    /// @brief Makes a stream.
    /// @param state The state it shares with the test.
    explicit ScriptedStream(std::shared_ptr<StreamState> state) : state_(std::move(state)) {}
    /// @brief Marks the state as no longer alive.
    ~ScriptedStream() override { state_->alive = false; }

    /// @inheritdoc
    std::expected<std::vector<std::uint8_t>, StreamEnd> read(std::chrono::milliseconds wait) override
    {
        ++state_->reads;
        if (state_->fail_read.load()) { throw std::runtime_error("fixture read failure"); }
        std::unique_lock lock(state_->mutex);
        state_->changed.wait_for(lock, wait, [this] { return !state_->script.empty(); });
        if (state_->script.empty()) { return std::unexpected(StreamEnd::idle); }
        auto item = std::move(state_->script.front());
        state_->script.pop_front();
        if (item.ends) { return std::unexpected(item.reason); }
        return std::move(item.bytes);
    }

    /// @inheritdoc
    std::vector<application::ListedComponent> components() const override
    {
        const std::scoped_lock lock(state_->mutex);
        return state_->listed;
    }

private:
    /// @brief The state shared with the test.
    std::shared_ptr<StreamState> state_;
};

/// @brief Opens scripted streams.
class ScriptedStreams final : public ChannelStreams {
public:
    /// @inheritdoc
    std::expected<std::unique_ptr<ChannelStream>, ChannelOpenError> open(std::uint32_t number) override
    {
        {
            std::unique_lock gate(gate_mutex);
            ++entered;
            gate_changed.wait(gate, [&] { return !held.contains(number); });
        }
        if (fail_next.exchange(false)) { throw std::runtime_error("fixture open failure"); }
        const std::scoped_lock lock(mutex);
        if (refusal.has_value()) { return std::unexpected(*refusal); }
        auto state = std::make_shared<StreamState>();
        state->listed = listing;
        state->fail_read = fail_reads.load();
        states[number] = state;
        ++opens;
        return std::make_unique<ScriptedStream>(state);
    }

    /// @brief Gets the state of the stream opened last for a channel.
    /// @param number The channel.
    /// @return The state.
    std::shared_ptr<StreamState> state_of(std::uint32_t number)
    {
        const std::scoped_lock lock(mutex);
        return states.at(number);
    }

    /// @brief Makes the opening of a channel wait until `release` is called for it.
    /// @param number The channel.
    void hold(std::uint32_t number)
    {
        const std::scoped_lock gate(gate_mutex);
        held.insert(number);
    }

    /// @brief Lets the openings held for a channel go on.
    /// @param number The channel.
    void release(std::uint32_t number)
    {
        {
            const std::scoped_lock gate(gate_mutex);
            held.erase(number);
        }
        gate_changed.notify_all();
    }

    /// @brief How many streams were opened.
    std::atomic<int> opens{0};
    /// @brief How many openings were started, the held ones included.
    std::atomic<int> entered{0};
    /// @brief Makes the next opening throw.
    std::atomic<bool> fail_next{false};
    /// @brief Makes every read of a stream opened from now on throw.
    std::atomic<bool> fail_reads{false};
    /// @brief Guards the held channels.
    std::mutex gate_mutex;
    /// @brief Signals the release of a channel.
    std::condition_variable gate_changed;
    /// @brief The channels whose openings wait.
    std::set<std::uint32_t> held;
    /// @brief The refusal the openings give, if any.
    std::optional<ChannelOpenError> refusal;
    /// @brief The programme map every stream opened from now on lists.
    std::vector<application::ListedComponent> listing;
    /// @brief Guards the refusal, the listing and the states.
    std::mutex mutex;
    /// @brief The state of the stream opened last for each channel.
    std::map<std::uint32_t, std::shared_ptr<StreamState>> states;
};

/// @brief A source of teletext PIDs that answers from tables.
class FixedPids final : public TeletextPidSource {
public:
    /// @inheritdoc
    bool lists(std::uint32_t channel) const override { return pids.contains(channel) || without_teletext.contains(channel) || undescribed.contains(channel); }

    /// @inheritdoc
    bool described(std::uint32_t channel) const override { return !undescribed.contains(channel); }

    /// @inheritdoc
    std::optional<std::uint16_t> pid_of(std::uint32_t channel) const override
    {
        ++lookups;
        const auto found = pids.find(channel);
        if (found == pids.end()) { return std::nullopt; }
        return found->second;
    }

    /// @brief The PID of each channel that carries teletext.
    std::map<std::uint32_t, std::uint16_t> pids{{7, teletext_pid}, {8, teletext_pid}, {9, teletext_pid}};
    /// @brief Channels the line-up holds that carry no teletext.
    std::set<std::uint32_t> without_teletext{20};
    /// @brief Channels the line-up holds with no components, as one saved before the programme maps were kept does.
    std::set<std::uint32_t> undescribed{};
    /// @brief How many PID lookups were made.
    mutable std::atomic<unsigned> lookups{0};
};

/// @brief Tells whether a session ended for a reason.
/// @param session The session.
/// @param reason The reason.
/// @return `true` if the session ended and for that reason; `false` while it runs or if it ended otherwise.
inline bool ended_as(const application::teletext::TeletextSession& session, application::teletext::TeletextSessionEnd reason)
{
    const auto end = session.end();
    return end.has_value() && *end == reason;
}

/// @brief Keeps every report of a session end.
class Reports final : public application::teletext::TeletextSessionObserver {
public:
    /// @inheritdoc
    void ended(const TeletextSessionReport& report) override { add(report); }

    /// @brief Keeps a report.
    /// @param report The report.
    /// @exception std::runtime_error When `throws` is set.
    void add(const TeletextSessionReport& report)
    {
        {
            const std::scoped_lock lock(mutex);
            if (throws) { throw std::runtime_error("fixture reporter failure"); }
            reports.push_back(report);
        }
        changed.notify_all();
    }

    /// @brief Counts the reports.
    /// @return The count.
    std::size_t count()
    {
        const std::scoped_lock lock(mutex);
        return reports.size();
    }

    /// @brief Waits for a number of reports.
    /// @param count The number.
    /// @return `true` if that many reports arrive within five seconds; otherwise `false`.
    bool wait_for_count(std::size_t count)
    {
        std::unique_lock lock(mutex);
        return changed.wait_for(lock, 5s, [&] { return reports.size() >= count; });
    }

    /// @brief Guards the reports.
    std::mutex mutex;
    /// @brief Signals a new report.
    std::condition_variable changed;
    /// @brief The reports, in order.
    std::vector<TeletextSessionReport> reports;
    /// @brief Makes the observer throw as it takes a report.
    bool throws = false;
};

/// @brief Makes the limits of a session for a case.
/// @param idle How long a session with no viewer is kept.
/// @param silence How long a stream may give no byte before the session ends.
/// @return The limits.
inline TeletextSessionLimits limits(std::chrono::milliseconds idle = 1000ms, std::chrono::milliseconds silence = 3'600'000ms)
{
    TeletextSessionLimits made;
    made.max_sessions = 2;
    made.idle_time = idle;
    made.read_wait = 2ms;
    made.silence_patience = silence;
    return made;
}

} // namespace qvn::testing
