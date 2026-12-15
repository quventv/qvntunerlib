#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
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
using Bytes = std::vector<std::uint8_t>;

inline constexpr std::uint16_t teletext_pid = 0x0150;

/// @brief Holds what a scripted stream will give, shared between the stream and the test.
struct StreamState {
    struct Item {
        bool ends;
        Bytes bytes;
        StreamEnd reason;
    };

    void push(Bytes bytes)
    {
        {
            const std::scoped_lock lock(mutex);
            script.push_back({false, std::move(bytes), StreamEnd::idle});
        }
        changed.notify_all();
    }

    void end(StreamEnd reason)
    {
        {
            const std::scoped_lock lock(mutex);
            script.push_back({true, {}, reason});
        }
        changed.notify_all();
    }

    std::mutex mutex;
    std::condition_variable changed;
    std::deque<Item> script;
    /// @brief What the stream says its programme map lists; nothing until the map is read.
    std::vector<application::ListedComponent> listed;
    std::atomic<bool> alive{true};
    std::atomic<bool> fail_read{false};
    std::atomic<unsigned> reads{0};
};

class ScriptedStream final : public ChannelStream {
public:
    explicit ScriptedStream(std::shared_ptr<StreamState> state) : state_(std::move(state)) {}
    ~ScriptedStream() override { state_->alive = false; }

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

    std::vector<application::ListedComponent> components() const override
    {
        const std::scoped_lock lock(state_->mutex);
        return state_->listed;
    }

private:
    std::shared_ptr<StreamState> state_;
};

class ScriptedStreams final : public ChannelStreams {
public:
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

    std::shared_ptr<StreamState> state_of(std::uint32_t number)
    {
        const std::scoped_lock lock(mutex);
        return states.at(number);
    }

    /// @brief Makes the opening of a channel wait until `release` is called for it.
    void hold(std::uint32_t number)
    {
        const std::scoped_lock gate(gate_mutex);
        held.insert(number);
    }

    /// @brief Lets the openings held for a channel go on.
    void release(std::uint32_t number)
    {
        {
            const std::scoped_lock gate(gate_mutex);
            held.erase(number);
        }
        gate_changed.notify_all();
    }

    std::atomic<int> opens{0};
    std::atomic<int> entered{0};
    std::atomic<bool> fail_next{false};
    /// @brief Makes every read of a stream opened from now on throw.
    std::atomic<bool> fail_reads{false};
    std::mutex gate_mutex;
    std::condition_variable gate_changed;
    std::set<std::uint32_t> held;
    std::optional<ChannelOpenError> refusal;
    /// @brief The programme map every stream opened from now on lists.
    std::vector<application::ListedComponent> listing;
    std::mutex mutex;
    std::map<std::uint32_t, std::shared_ptr<StreamState>> states;
};

class FixedPids final : public TeletextPidSource {
public:
    bool lists(std::uint32_t channel) const override { return pids.contains(channel) || without_teletext.contains(channel) || undescribed.contains(channel); }

    bool described(std::uint32_t channel) const override { return !undescribed.contains(channel); }

    std::optional<std::uint16_t> pid_of(std::uint32_t channel) const override
    {
        ++lookups;
        const auto found = pids.find(channel);
        if (found == pids.end()) { return std::nullopt; }
        return found->second;
    }

    std::map<std::uint32_t, std::uint16_t> pids{{7, teletext_pid}, {8, teletext_pid}, {9, teletext_pid}};
    /// @brief Channels the line-up holds that carry no teletext.
    std::set<std::uint32_t> without_teletext{20};
    /// @brief Channels the line-up holds with no components, as one saved before the programme maps were kept does.
    std::set<std::uint32_t> undescribed{};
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
    void ended(const TeletextSessionReport& report) override { add(report); }

    void add(const TeletextSessionReport& report)
    {
        {
            const std::scoped_lock lock(mutex);
            if (throws) { throw std::runtime_error("fixture reporter failure"); }
            reports.push_back(report);
        }
        changed.notify_all();
    }

    std::size_t count()
    {
        const std::scoped_lock lock(mutex);
        return reports.size();
    }

    bool wait_for_count(std::size_t count)
    {
        std::unique_lock lock(mutex);
        return changed.wait_for(lock, 5s, [&] { return reports.size() >= count; });
    }

    std::mutex mutex;
    std::condition_variable changed;
    std::vector<TeletextSessionReport> reports;
    bool throws = false;
};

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
