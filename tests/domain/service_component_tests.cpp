#include <memory>

#include <catch2/catch_test_macros.hpp>

#include "domain/service_component.hpp"

using namespace qvn::domain;

namespace {

/// @brief A visitor that counts the instances alive.
class CountingVisitor final : public ServiceComponentVisitor<int> {
public:
    explicit CountingVisitor(int& alive) : alive_(alive) { ++alive_; }
    ~CountingVisitor() override { --alive_; }
    CountingVisitor(const CountingVisitor&) = delete;
    CountingVisitor& operator=(const CountingVisitor&) = delete;

    int visit(const VideoComponent&) override { return 1; }
    int visit(const AudioComponent&) override { return 2; }
    int visit(const SubtitleComponent&) override { return 3; }
    int visit(const TeletextComponent&) override { return 4; }
    int visit(const DataComponent&) override { return 5; }

private:
    int& alive_;
};

} // namespace

TEST_CASE("A visitor of components is destroyed through its base", "[domain][component]")
{
    int alive = 0;
    {
        const std::unique_ptr<ServiceComponentVisitor<int>> visitor = std::make_unique<CountingVisitor>(alive);
        REQUIRE(alive == 1);
    }
    CHECK(alive == 0);
}