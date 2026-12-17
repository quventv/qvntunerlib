#include <filesystem>
#include <fstream>
#include <ios>
#include <string>
#include <string_view>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "../support/present.hpp"
#include "../support/scratch_path.hpp"
#include "adapters/linuxdvb/sysfs_usb_identity.hpp"

using qvn::adapters::linuxdvb::FrontendNode;
using qvn::adapters::linuxdvb::SysfsUsbIdentity;

namespace {

/// @brief Writes a file, making the folders it stands in.
/// @param file The file.
/// @param text The bytes.
void write_file(const std::filesystem::path& file, std::string_view text)
{
    std::filesystem::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary) << text;
}

/// @brief Writes the two identifier files of a device folder.
/// @param folder The device folder.
/// @param vendor The text of the vendor file.
/// @param product The text of the product file.
void write_identity(const std::filesystem::path& folder, std::string_view vendor, std::string_view product)
{
    write_file(folder / "idVendor", vendor);
    write_file(folder / "idProduct", product);
}

} // namespace

TEST_CASE("The identifiers beside the device of a frontend are read", "[linuxdvb][sysfs]")
{
    const qvn::testing::ScratchPath scratch("qvn-sysfs");
    write_identity(scratch.path() / "dvb0.frontend1" / "device", "2040\n", "8268\n");
    const SysfsUsbIdentity reader(scratch.path());
    const auto identity = reader.read(FrontendNode{0, 1});
    CHECK(qvn::testing::present(identity).vendor == 0x2040);
    CHECK(qvn::testing::present(identity).product == 0x8268);
}

TEST_CASE("The identifiers in the parent of the device of a frontend are read", "[linuxdvb][sysfs]")
{
    const qvn::testing::ScratchPath scratch("qvn-sysfs");
    std::filesystem::create_directories(scratch.path() / "dvb2.frontend0" / "device");
    write_identity(scratch.path() / "dvb2.frontend0", "0b05\n", "1234\n");
    const SysfsUsbIdentity reader(scratch.path());
    const auto identity = reader.read(FrontendNode{2, 0});
    CHECK(qvn::testing::present(identity).vendor == 0x0b05);
    CHECK(qvn::testing::present(identity).product == 0x1234);
}

TEST_CASE("The identifiers beside the device win over those of its parent", "[linuxdvb][sysfs]")
{
    const qvn::testing::ScratchPath scratch("qvn-sysfs");
    write_identity(scratch.path() / "dvb0.frontend0" / "device", "2040\n", "8268\n");
    write_identity(scratch.path() / "dvb0.frontend0", "ffff\n", "ffff\n");
    const auto identity = SysfsUsbIdentity(scratch.path()).read(FrontendNode{0, 0});
    CHECK(qvn::testing::present(identity).vendor == 0x2040);
}

TEST_CASE("Hexadecimal digits are read in either case and with no line end", "[linuxdvb][sysfs]")
{
    const qvn::testing::ScratchPath scratch("qvn-sysfs");
    write_identity(scratch.path() / "dvb0.frontend0" / "device", "BEEF", "dead");
    const auto identity = SysfsUsbIdentity(scratch.path()).read(FrontendNode{0, 0});
    CHECK(qvn::testing::present(identity).vendor == 0xBEEF);
    CHECK(qvn::testing::present(identity).product == 0xDEAD);
}

TEST_CASE("A frontend with no identifiers gives none", "[linuxdvb][sysfs]")
{
    const qvn::testing::ScratchPath scratch("qvn-sysfs");
    const SysfsUsbIdentity reader(scratch.path());
    SECTION("no folder for the frontend") { CHECK_FALSE(reader.read(FrontendNode{0, 0})); }
    SECTION("a folder with no identifier file")
    {
        std::filesystem::create_directories(scratch.path() / "dvb0.frontend0" / "device");
        CHECK_FALSE(reader.read(FrontendNode{0, 0}));
    }
    SECTION("a vendor with no product")
    {
        write_file(scratch.path() / "dvb0.frontend0" / "device" / "idVendor", "2040\n");
        CHECK_FALSE(reader.read(FrontendNode{0, 0}));
    }
    SECTION("the identifiers of another frontend")
    {
        write_identity(scratch.path() / "dvb0.frontend0" / "device", "2040\n", "8268\n");
        CHECK_FALSE(reader.read(FrontendNode{1, 0}));
        CHECK_FALSE(reader.read(FrontendNode{0, 1}));
    }
}

TEST_CASE("An identifier that is not four hexadecimal digits gives none", "[linuxdvb][sysfs]")
{
    const auto text = GENERATE(as<std::string>{}, "", "\n", "204\n", "20400\n", "204g\n", "0x20\n", " 204\n", "2040\n\n", "-204\n", "2040 x\n",
        "20 40\n", "2040\r\n", "\xD9\xA0\xD9\xA0\n");
    INFO(text);
    const qvn::testing::ScratchPath scratch("qvn-sysfs");
    write_identity(scratch.path() / "dvb0.frontend0" / "device", text, "8268\n");
    CHECK_FALSE(SysfsUsbIdentity(scratch.path()).read(FrontendNode{0, 0}));
    write_identity(scratch.path() / "dvb0.frontend0" / "device", "2040\n", text);
    CHECK_FALSE(SysfsUsbIdentity(scratch.path()).read(FrontendNode{0, 0}));
}
