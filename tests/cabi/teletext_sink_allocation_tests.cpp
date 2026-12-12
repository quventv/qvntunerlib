#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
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

thread_local Allocation allocation = Allocation::normal;

/// @brief Sets how the arrays of this thread are allocated for the scope.
class Allocating final {
public:
    explicit Allocating(Allocation next) noexcept { allocation = next; }
    ~Allocating() { allocation = Allocation::normal; }
    Allocating(const Allocating&) = delete;
    Allocating& operator=(const Allocating&) = delete;
};

/// @brief Keeps what a subscription's function was given and whether the lines ended in a null pointer.
struct Heard {
    struct Event {
        std::uint32_t kind;
        std::uint64_t missed;
        std::uint64_t event_sequence;
        std::uint32_t line_count;
        bool terminated;
    };

    std::vector<Event> events;

    static void take(void* user, const qvn_teletext_event* event)
    {
        static_cast<Heard*>(user)->events.push_back({event->kind, event->missed, event->event_sequence, event->line_count,
            event->lines != nullptr && event->lines[event->line_count] == nullptr});
    }
};

/// @brief Keeps the lines written to it.
class Lines final : public qvntuner::LogSink {
public:
    void write(Level level, std::string_view message) noexcept override
    {
        try {
            levels.push_back(level);
            texts.emplace_back(message);
        } catch (...) {
            // A line that cannot be kept is not counted.
        }
    }

    std::vector<Level> levels;
    std::vector<std::string> texts;
};

} // namespace

// The sink asks for this form of allocation.
void* operator new[](std::size_t size, const std::nothrow_t&) noexcept
{
    if (allocation == Allocation::refused) { return nullptr; }
    void* const memory = std::malloc(size == 0 ? 1 : size);
    if (memory != nullptr && allocation == Allocation::poisoned) { std::memset(memory, 0xAB, size); }
    return memory;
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

    REQUIRE(heard.events.size() == 1);
    CHECK(heard.events.front().kind == QVN_TELETEXT_EVENT_MISSED);
    CHECK(heard.events.front().missed == 1);
}
