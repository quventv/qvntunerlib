#include <cstddef>
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "application/device_views.hpp"
#include "application/table_text.hpp"
#include "application/usb_identifier_text.hpp"

using namespace qvn::application;

namespace {

/// @brief An inventory that lists what it was given.
class ListedInventory final : public DeviceInventory {
public:
    /// @brief Makes the inventory.
    /// @param answer The devices, or the failure.
    explicit ListedInventory(std::expected<std::vector<TunerDevice>, TunerError> answer) : answer_(std::move(answer)) {}

    /// @inheritdoc
    [[nodiscard]] std::expected<std::vector<TunerDevice>, TunerError> list() const override { return answer_; }

private:
    /// @brief What the inventory lists.
    std::expected<std::vector<TunerDevice>, TunerError> answer_;
};

/// @brief The fields of a line.
using Fields = std::vector<std::string_view>;

} // namespace

TEST_CASE("A table gives the fields of each line that has any, numbered by its place in the text", "[application][table]")
{
    TableText table("# head\r\n\r\n  one\ttwo  three # tail\r\n\t \n#\nfour");

    const auto first = table.next();
    const auto second = table.next();

    REQUIRE(first);
    CHECK(first->number == 3);
    CHECK(first->fields == Fields{"one", "two", "three"});
    REQUIRE(second);
    CHECK(second->number == 6);
    CHECK(second->fields == Fields{"four"});
    CHECK_FALSE(table.next());
    CHECK_FALSE(table.next());
}

TEST_CASE("A table of nothing but comments and blanks has no line", "[application][table]")
{
    CHECK_FALSE(TableText("").next());
    CHECK_FALSE(TableText("\n\n\n").next());
    CHECK_FALSE(TableText("  # a\n\t#b").next());
    CHECK(TableText("a#b").next()->fields == Fields{"a"});
}

TEST_CASE("A USB identifier is four small hexadecimal digits, and absent or zero writes nothing", "[application][usb]")
{
    CHECK_FALSE(UsbIdentifierText().written(std::nullopt));
    CHECK_FALSE(UsbIdentifierText().written(0));
    CHECK(UsbIdentifierText().written(1) == "0001");
    CHECK(UsbIdentifierText().written(0xABCD) == "abcd");
    CHECK(UsbIdentifierText().written(0xFFFF) == "ffff");
}

TEST_CASE("The views of an inventory show every device ready and locate one by its position", "[application][device]")
{
    const std::vector<TunerDevice> devices{TunerDevice{"first", {}, {}}, TunerDevice{"second", {}, {}}};
    const ListedInventory inventory(devices);
    const InventoryViews views(inventory);

    const auto listed = views.list();
    const auto second = views.locate(1);
    const auto past = views.locate(2);

    REQUIRE(listed);
    REQUIRE(listed->size() == 2);
    CHECK(listed->at(0).status == DeviceStatus::ready);
    CHECK(listed->at(1).device == devices[1]);
    REQUIRE(second);
    CHECK(second->position == 1);
    CHECK(second->view.device == devices[1]);
    REQUIRE_FALSE(past);
    CHECK(past.error().kind == LocateRefusal::Kind::unknown_device);
}

TEST_CASE("The views of an inventory that cannot list pass its cause on", "[application][device]")
{
    const ListedInventory inventory{std::unexpected(TunerError::gone)};
    const InventoryViews views(inventory);

    const auto listed = views.list();
    const auto located = views.locate(0);

    REQUIRE_FALSE(listed);
    CHECK(listed.error() == TunerError::gone);
    REQUIRE_FALSE(located);
    CHECK(located.error().kind == LocateRefusal::Kind::inventory_failed);
    CHECK(located.error().cause == TunerError::gone);
}
