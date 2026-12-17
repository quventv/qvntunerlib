#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <new>
#include <string>
#include <string_view>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "cabi/teletext_sink.hpp"
#include "qvntuner/qvntuner.h"

namespace {

/// @brief What the next array allocated without throwing does.
enum class Allocation { normal, poisoned, refused };

/// @brief How the arrays of this thread are allocated now.
thread_local Allocation allocation = Allocation::normal;
/// @brief The arrays of this thread asked for without throwing since the scope began.
thread_local std::size_t asked = 0;

/// @brief Sets how the arrays of this thread are allocated for the scope.
class Allocating final {
public:
    /// @brief Starts the scope.
    /// @param next How the arrays are allocated until the scope ends.
    explicit Allocating(Allocation next) noexcept
    {
        allocation = next;
        asked = 0;
    }

    /// @brief Ends the scope.
    ~Allocating() { allocation = Allocation::normal; }
    Allocating(const Allocating&) = delete;
    Allocating& operator=(const Allocating&) = delete;
};

/// @brief Keeps what a subscription's function was given and whether the lines ended in a null pointer.
struct Heard {
    /// @brief What a case reads of an event.
    struct Event {
        /// @brief The kind of the event.
        std::uint32_t kind;
        /// @brief How many events were missed.
        std::uint64_t missed;
        /// @brief The sequence of the event in its subscription.
        std::uint64_t event_sequence;
        /// @brief The number of lines of the cue.
        std::uint32_t line_count;
        /// @brief Whether the lines ended in a null pointer.
        bool terminated;
    };

    /// @brief The events, in order.
    std::vector<Event> events;

    /// @brief The function the library calls.
    /// @param user The `Heard` of the case.
    /// @param event The record, valid during the call only.
    static void take(void* user, const qvn_teletext_event* event)
    {
        static_cast<Heard*>(user)->events.push_back({event->kind, event->missed, event->event_sequence, event->line_count,
            event->lines != nullptr && event->lines[event->line_count] == nullptr});
    }
};

/// @brief Keeps the lines written to it.
class Lines final : public qvntuner::LogSink {
public:
    /// @inheritdoc
    void write(Level level, std::string_view message) noexcept override
    {
        try {
            levels.push_back(level);
            texts.emplace_back(message);
        } catch (...) {
            // A line that cannot be kept is not counted.
        }
    }

    /// @brief The levels of the lines, in order.
    std::vector<Level> levels;
    /// @brief The texts of the lines, in order.
    std::vector<std::string> texts;
};

} // namespace

/// @brief Stands in for the allocation the sink asks for, with the plain `new[]` that the `delete[]` of the sink pairs with.
/// @param size The bytes.
/// @return The memory, or null when the case refuses it.
void* operator new[](std::size_t size, const std::nothrow_t&) noexcept
{
    ++asked;
    if (allocation == Allocation::refused) { return nullptr; }
    try {
        void* const memory = ::operator new[](size);
        if (allocation == Allocation::poisoned) { std::memset(memory, 0xAB, size); }
        return memory;
    } catch (...) {
        return nullptr;
    }
}

TEST_CASE("The lines of a cue end in a null pointer whatever the memory held before", "[cabi][teletext][isolated]")
{
    Heard heard;
    qvn::cabi::TeletextCallbackSink sink(&Heard::take, &heard);
    {
        const Allocating poisoned(Allocation::poisoned);
        sink.deliver({1, qvntuner::TeletextCueShown{90'000, 45'000, {"Prima", "Seconda", "Terza"}}});
        sink.deliver({2, qvntuner::TeletextCueShown{90'000, 45'000, {}}});
    }

    // Both cues asked for their lines.
    CHECK(asked == 2);
    REQUIRE(heard.events.size() == 2);
    CHECK(heard.events[0].line_count == 3);
    CHECK(heard.events[0].terminated);
    CHECK(heard.events[1].line_count == 0);
    CHECK(heard.events[1].terminated);
}

TEST_CASE("A cue whose lines cannot be allocated is told as one missed and warned of, and the next one is told whole", "[cabi][teletext][isolated]")
{
    Heard heard;
    const auto log = std::make_shared<Lines>();
    qvn::cabi::TeletextCallbackSink sink(&Heard::take, &heard, log);
    {
        const Allocating refused(Allocation::refused);
        sink.deliver({5, qvntuner::TeletextCueShown{90'000, 45'000, {"Una riga"}}});
        // Events with no lines need no allocation.
        sink.deliver({6, qvntuner::TeletextMissed{3}});
        sink.deliver({7, qvntuner::TeletextEnded{qvntuner::TeletextEndReason::stopped}});
    }
    CHECK(asked == 1);
    sink.deliver({8, qvntuner::TeletextCueShown{90'000, 45'000, {"Una riga"}}});

    REQUIRE(heard.events.size() == 4);
    CHECK(heard.events[0].kind == QVN_TELETEXT_EVENT_MISSED);
    CHECK(heard.events[0].missed == 1);
    CHECK(heard.events[0].event_sequence == 5);
    CHECK(heard.events[0].line_count == 0);
    CHECK(heard.events[1].kind == QVN_TELETEXT_EVENT_MISSED);
    CHECK(heard.events[1].missed == 3);
    CHECK(heard.events[2].kind == QVN_TELETEXT_EVENT_ENDED);
    CHECK(heard.events[3].kind == QVN_TELETEXT_EVENT_CUE);
    CHECK(heard.events[3].line_count == 1);
    CHECK(heard.events[3].terminated);
    REQUIRE(log->levels.size() == 1);
    CHECK(log->levels.front() == qvntuner::LogSink::Level::warning);
}

TEST_CASE("A cue that cannot be allocated is told as one missed even when the caller gave no log", "[cabi][teletext][isolated]")
{
    Heard heard;
    qvn::cabi::TeletextCallbackSink sink(&Heard::take, &heard);
    {
        const Allocating refused(Allocation::refused);
        sink.deliver({9, qvntuner::TeletextCueShown{0, 0, {"Una riga"}}});
    }

    CHECK(asked == 1);
    REQUIRE(heard.events.size() == 1);
    CHECK(heard.events.front().kind == QVN_TELETEXT_EVENT_MISSED);
    CHECK(heard.events.front().missed == 1);
}
