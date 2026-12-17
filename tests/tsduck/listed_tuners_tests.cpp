#include <cstddef>
#include <memory>
#include <stdexcept>
#include <utility>
#include <vector>

#include "adapters/tsduck/tsduck_listed_tuners.hpp"
#include "tsNullReport.h"
#include "tsTuner.h"

// TSDuck's headers undefine CHECK: Catch comes after them.
#include <catch2/catch_test_macros.hpp>

using namespace qvn;

namespace {

/// @brief A tuner that counts how often it was closed.
class CountingTuner final : public ts::Tuner {
public:
    /// @brief Takes the context and the count of closings.
    /// @param duck The context.
    /// @param closes The count.
    CountingTuner(ts::DuckContext& duck, std::shared_ptr<int> closes) : ts::Tuner(duck), closes_(std::move(closes)) {}

    /// @inheritdoc
    bool close(bool) override
    {
        ++*closes_;
        return true;
    }

private:
    /// @brief How many times the tuner was closed.
    std::shared_ptr<int> closes_;
};

/// @brief Makes the tuners a lister opens, one counter for each.
struct Opened {
    /// @brief Makes a counter for each tuner.
    /// @param count The number of tuners.
    explicit Opened(std::size_t count) : closes(count) {
        for (auto& each : closes) { each = std::make_shared<int>(0); }
    }

    /// @brief Opens every tuner and answers whether the machine had no other.
    /// @param duck The context.
    /// @param tuners Receives the tuners.
    /// @param whole What to answer.
    /// @return `whole`.
    bool open(ts::DuckContext& duck, ts::TunerPtrVector& tuners, bool whole) const
    {
        for (const auto& each : closes) { tuners.push_back(std::make_shared<CountingTuner>(duck, each)); }
        return whole;
    }

    /// @brief Counts the closings of all the tuners.
    /// @return The count.
    [[nodiscard]] int total() const
    {
        int sum = 0;
        for (const auto& each : closes) { sum += *each; }
        return sum;
    }

    /// @brief The count of closings of each tuner.
    std::vector<std::shared_ptr<int>> closes;
};

} // namespace

TEST_CASE("The tuners of a list stay open while it lives and are closed once each when it is destroyed", "[tsduck][tuners]")
{
    ts::DuckContext duck(&NULLREP);
    const Opened opened(3);
    {
        const adapters::ListedTuners listed(duck, [&](ts::DuckContext& context, ts::TunerPtrVector& tuners) { return opened.open(context, tuners, true); });

        CHECK(listed.complete());
        CHECK(listed.tuners().size() == 3);
        CHECK(opened.total() == 0);
    }

    for (const auto& each : opened.closes) { CHECK(*each == 1); }
}

TEST_CASE("The tuners a lister opened before it gave up are closed, and the list says it is not whole", "[tsduck][tuners]")
{
    ts::DuckContext duck(&NULLREP);
    const Opened opened(2);
    {
        const adapters::ListedTuners listed(duck, [&](ts::DuckContext& context, ts::TunerPtrVector& tuners) { return opened.open(context, tuners, false); });

        CHECK_FALSE(listed.complete());
        CHECK(listed.tuners().size() == 2);
    }

    for (const auto& each : opened.closes) { CHECK(*each == 1); }
}

TEST_CASE("A lister that throws leaves none of the tuners it opened open and its error reaches the caller", "[tsduck][tuners]")
{
    ts::DuckContext duck(&NULLREP);
    const Opened opened(2);

    CHECK_THROWS_AS(adapters::ListedTuners(duck, [&](ts::DuckContext& context, ts::TunerPtrVector& tuners) -> bool {
        static_cast<void>(opened.open(context, tuners, true));
        throw std::runtime_error("enumeration");
    }), std::runtime_error);

    for (const auto& each : opened.closes) { CHECK(*each == 1); }
}

TEST_CASE("An empty slot in the list is passed over, and an empty list closes nothing", "[tsduck][tuners]")
{
    ts::DuckContext duck(&NULLREP);
    const Opened opened(1);
    {
        const adapters::ListedTuners listed(duck, [&](ts::DuckContext& context, ts::TunerPtrVector& tuners) {
            tuners.push_back(nullptr);
            return opened.open(context, tuners, true);
        });

        CHECK(listed.tuners().size() == 2);
    }
    CHECK(*opened.closes.front() == 1);

    const adapters::ListedTuners none(duck, [](ts::DuckContext&, ts::TunerPtrVector&) { return true; });
    CHECK(none.complete());
    CHECK(none.tuners().empty());
}
