#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <spdlog/logger.h>
#include <spdlog/sinks/ostream_sink.h>

#include "../support/logo_images.hpp"
#include "application/logo_archive.hpp"
#include "application/silent_diagnostics.hpp"
#include "host/file_logo_storage.hpp"
#include "scratch_path.hpp"

namespace {

using namespace qvn;
namespace fs = std::filesystem;
using application::LogoError;
using application::LogoKind;

/// @brief Makes a PNG image.
/// @param size The size in bytes.
/// @return The bytes.
std::vector<std::byte> png(std::size_t size = 32) { return qvn::testing::logo_image(qvn::testing::LogoImage::png, size, 0x33); }
/// @brief Makes a WebP image.
/// @param size The size in bytes.
/// @return The bytes.
std::vector<std::byte> webp(std::size_t size = 32) { return qvn::testing::logo_image(qvn::testing::LogoImage::webp, size, 0x33); }

/// @brief Names a service of the test network.
/// @param number The service identifier.
/// @return The identity.
domain::ServiceIdentity service(std::uint16_t number) { return {8572, 203, domain::ServiceId(number)}; }

/// @brief A data folder of its own, a log it keeps and the storage over it.
class LogoFolder final {
public:
    /// @brief Makes the data folder.
    LogoFolder() : data(qvn::testing::ScratchPath("qvn-logos").path()),
        logger(std::make_shared<spdlog::logger>("logos", std::make_shared<spdlog::sinks::ostream_sink_mt>(messages)))
    {
        if (!fs::create_directory(data)) { throw std::runtime_error("cannot create the data folder of the fixture"); }
    }
    /// @brief Removes the data folder.
    ~LogoFolder()
    {
        std::error_code ignored;
        fs::remove_all(data, ignored);
    }
    /// @brief Opens the storage.
    /// @return The storage.
    [[nodiscard]] std::unique_ptr<host::FileLogoStorage> storage() const { return std::make_unique<host::FileLogoStorage>(data, logger); }
    /// @brief Gets the folder of the logos.
    /// @return The path.
    [[nodiscard]] fs::path folder() const { return data / host::FileLogoStorage::folder_name; }
    /// @brief Writes a file into the folder of the logos.
    /// @param name The name of the file.
    /// @param bytes The bytes.
    void put(const std::string& name, const std::vector<std::byte>& bytes) const
    {
        fs::create_directories(folder());
        std::ofstream(folder() / name, std::ios::binary).write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    }
    /// @brief Lists the names in the folder of the logos.
    /// @return The names.
    [[nodiscard]] std::set<std::string> names() const
    {
        std::set<std::string> found;
        std::error_code ignored;
        for (const auto& entry : fs::directory_iterator(folder(), ignored)) { found.insert(entry.path().filename().string()); }
        return found;
    }

    /// @brief The data folder.
    fs::path data;
    /// @brief The lines the logger wrote.
    std::ostringstream messages;
    /// @brief The logger of the storage.
    std::shared_ptr<spdlog::logger> logger;
};

} // namespace

TEST_CASE("A data folder with no logos lists nothing and makes no folder", "[logo][host]")
{
    const LogoFolder folder;
    const auto owned = folder.storage();
    auto& storage = *owned;

    CHECK(storage.list()->empty());
    CHECK_FALSE(fs::exists(folder.folder()));
    CHECK(storage.read(service(1), LogoKind::png).error() == LogoError::absent);
    CHECK(storage.remove(service(1)).error() == LogoError::absent);
}

TEST_CASE("A logo is a file named by the identity of its service and the extension of its format", "[logo][host]")
{
    const LogoFolder folder;
    const auto owned = folder.storage();
    auto& storage = *owned;

    REQUIRE(storage.write(service(1551), LogoKind::png, png(100)).has_value());

    CHECK(folder.names() == std::set<std::string>{"8572.203.1551.png"});
    CHECK(storage.read(service(1551), LogoKind::png).value() == png(100));
    const auto listed = storage.list().value();
    REQUIRE(listed.size() == 1);
    CHECK(listed[0].service == service(1551));
    CHECK(listed[0].kind == LogoKind::png);
    CHECK(listed[0].size == 100);
}

TEST_CASE("Replacing a logo with another format leaves the one file and no temporary", "[logo][host]")
{
    const LogoFolder folder;
    const auto owned = folder.storage();
    auto& storage = *owned;
    REQUIRE(storage.write(service(1), LogoKind::png, png()).has_value());
    REQUIRE(storage.write(service(1), LogoKind::webp, webp(60)).has_value());

    CHECK(folder.names() == std::set<std::string>{"8572.203.1.webp"});
    CHECK(storage.read(service(1), LogoKind::png).error() == LogoError::absent);
    CHECK(storage.read(service(1), LogoKind::webp)->size() == 60);
}

TEST_CASE("Replacing a logo with the same format changes the bytes whole", "[logo][host]")
{
    const LogoFolder folder;
    const auto owned = folder.storage();
    auto& storage = *owned;
    REQUIRE(storage.write(service(1), LogoKind::png, png(10)).has_value());
    REQUIRE(storage.write(service(1), LogoKind::png, png(500)).has_value());

    CHECK(storage.read(service(1), LogoKind::png).value() == png(500));
    CHECK(folder.names().size() == 1);
}

TEST_CASE("Files that are no logo are left alone and never listed", "[logo][host]")
{
    const LogoFolder folder;
    folder.put("readme.txt", png());
    folder.put("1.2.3.svg", png());
    // A leading zero would name one service twice.
    folder.put("01.2.3.png", png());
    folder.put("1.2.png", png());
    folder.put("a.b.c.png", png());
    folder.put("999999.1.1.png", png());
    folder.put("65536.1.1.png", png());
    folder.put("1.2.3.png.tmp", png());
    folder.put("1.2.3.PNG", png());
    fs::create_directories(folder.folder() / "4.5.6.png");
    folder.put("7.8.9.webp", webp(44));
    const auto owned = folder.storage();
    auto& storage = *owned;

    const auto listed = storage.list().value();
    REQUIRE(listed.size() == 1);
    CHECK(listed[0].service == domain::ServiceIdentity{7, 8, domain::ServiceId(9)});
    CHECK(listed[0].size == 44);
    CHECK(folder.names().size() == 11);
}

TEST_CASE("A file larger than the largest logo is a storage fault and is not read", "[logo][host]")
{
    const LogoFolder folder;
    folder.put("1.2.3.png", png(application::LogoKinds::most_bytes + 100));
    const auto owned = folder.storage();
    auto& storage = *owned;

    CHECK(storage.read({1, 2, domain::ServiceId(3)}, LogoKind::png).error() == LogoError::storage);
}

TEST_CASE("Removing a logo takes every file of the service and no other", "[logo][host]")
{
    const LogoFolder folder;
    const auto owned = folder.storage();
    auto& storage = *owned;
    REQUIRE(storage.write(service(1), LogoKind::png, png()).has_value());
    REQUIRE(storage.write(service(2), LogoKind::png, png()).has_value());
    folder.put("8572.203.1.jpg", png());

    REQUIRE(storage.remove(service(1)).has_value());

    CHECK(folder.names() == std::set<std::string>{"8572.203.2.png"});
    CHECK(storage.remove(service(1)).error() == LogoError::absent);
}

TEST_CASE("The logos an archive set are there when the next session opens the same folder", "[logo][host]")
{
    const LogoFolder folder;
    std::string version;
    {
        application::LogoArchive archive(folder.storage(), std::make_shared<application::SilentDiagnostics>());
        version = archive.set(service(1), png(300))->version;
        REQUIRE(archive.set(service(2), webp(80)).has_value());
        REQUIRE(archive.remove(service(2)).has_value());
    }
    application::LogoArchive reopened(folder.storage(), std::make_shared<application::SilentDiagnostics>());

    CHECK(reopened.info(service(1))->version == version);
    CHECK(reopened.get(service(1))->bytes == png(300));
    CHECK_FALSE(reopened.info(service(2)).has_value());
}

TEST_CASE("A data folder that is a file makes every write a storage fault and loses nothing", "[logo][host]")
{
    const LogoFolder folder;
    std::ofstream(folder.data / host::FileLogoStorage::folder_name) << "not a folder";
    const auto owned = folder.storage();
    auto& storage = *owned;

    CHECK(storage.write(service(1), LogoKind::png, png()).error() == LogoError::storage);
    CHECK(storage.list().error() == LogoError::storage);
    CHECK(fs::is_regular_file(folder.folder()));
}

TEST_CASE("The log never carries a path, an identity or a name", "[logo][host]")
{
    const LogoFolder folder;
    std::ofstream(folder.data / host::FileLogoStorage::folder_name) << "not a folder";
    const auto owned = folder.storage();
    auto& storage = *owned;
    (void)storage.write(service(1551), LogoKind::png, png());
    (void)storage.list();
    folder.logger->flush();

    const auto text = folder.messages.str();
    CHECK(text.find(folder.data.string()) == std::string::npos);
    CHECK(text.find("1551") == std::string::npos);
    CHECK(text.find("8572") == std::string::npos);
}

TEST_CASE("A service with the files of two formats has the one written last as its logo, whatever order the folder lists them in", "[logo][host]")
{
    const LogoFolder folder;
    folder.put("8572.203.5.png", png(40));
    folder.put("8572.203.5.webp", webp(50));
    folder.put("8572.203.6.png", png(60));
    const auto png_file = folder.folder() / "8572.203.5.png";
    const auto webp_file = folder.folder() / "8572.203.5.webp";
    const auto now = fs::file_time_type::clock::now();
    const auto sizes_of = [&](const std::vector<application::LogoEntry>& listed) {
        std::map<std::uint16_t, std::pair<LogoKind, std::size_t>> found;
        for (const auto& entry : listed) { found[entry.service.service.value()] = {entry.kind, entry.size}; }
        return found;
    };

    SECTION("the newer format wins")
    {
        fs::last_write_time(png_file, now - std::chrono::hours(2));
        fs::last_write_time(webp_file, now);
        const auto listed = folder.storage()->list().value();
        REQUIRE(listed.size() == 2);
        CHECK(sizes_of(listed).at(5) == std::pair{LogoKind::webp, std::size_t{50}});
        CHECK(sizes_of(listed).at(6) == std::pair{LogoKind::png, std::size_t{60}});
        const application::LogoArchive archive(folder.storage(), std::make_shared<application::SilentDiagnostics>());
        CHECK(archive.get(service(5)).value().bytes == webp(50));
    }
    SECTION("and so does the older format when it was written last")
    {
        fs::last_write_time(webp_file, now - std::chrono::hours(2));
        fs::last_write_time(png_file, now);
        const auto listed = folder.storage()->list().value();
        REQUIRE(listed.size() == 2);
        CHECK(sizes_of(listed).at(5) == std::pair{LogoKind::png, std::size_t{40}});
        const application::LogoArchive archive(folder.storage(), std::make_shared<application::SilentDiagnostics>());
        CHECK(archive.get(service(5)).value().bytes == png(40));
    }
    SECTION("two files of one instant give the same logo each time")
    {
        fs::last_write_time(webp_file, now);
        fs::last_write_time(png_file, now);
        for (int round = 0; round < 3; ++round) {
            const auto listed = folder.storage()->list().value();
            REQUIRE(listed.size() == 2);
            CHECK(sizes_of(listed).at(5).first == LogoKind::webp);
        }
    }
    SECTION("a removal takes both and leaves nothing to come back")
    {
        REQUIRE(folder.storage()->remove(service(5)).has_value());
        const auto listed = folder.storage()->list().value();
        REQUIRE(listed.size() == 1);
        CHECK(listed.front().service.service.value() == 6);
    }
}

TEST_CASE("A write that cannot remove the file of the other format still succeeds, says so, and lists only the new file", "[logo][host]")
{
    const LogoFolder folder;
    // A folder holding a file stands for one that stays.
    fs::create_directories(folder.folder() / "8572.203.5.webp");
    std::ofstream(folder.folder() / "8572.203.5.webp" / "held") << "x";
    const auto owned = folder.storage();
    auto& storage = *owned;

    CHECK(storage.write(service(5), LogoKind::png, png(40)).has_value());
    folder.logger->flush();

    CHECK(folder.messages.str().find("file of another format could not be removed") != std::string::npos);
    const auto listed = storage.list().value();
    REQUIRE(listed.size() == 1);
    CHECK(listed.front().kind == LogoKind::png);
    CHECK(listed.front().size == 40);
    CHECK(storage.read(service(5), LogoKind::png).value() == png(40));
}