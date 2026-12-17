#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <future>
#include <initializer_list>
#include <memory>
#include <set>
#include <span>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "../support/eventually.hpp"
#include "../support/logo_images.hpp"
#include "../support/manual_steady_clock.hpp"
#include "../support/recording_diagnostics.hpp"
#include "application/logo_archive.hpp"
#include "application/sha256.hpp"
#include "application/silent_diagnostics.hpp"

namespace {

using namespace qvn;
using application::LogoError;
using application::LogoKind;
using application::LogoKinds;

using qvn::testing::LogoImage;

/// @brief Makes an image that starts with the bytes given.
/// @param head The first bytes.
/// @param size The size of the image; the head alone when zero.
/// @return The image.
std::vector<std::byte> image(std::initializer_list<std::uint8_t> head, std::size_t size = 0) { return qvn::testing::image_with_head(head, size); }

/// @brief Makes a PNG.
/// @param size The size in bytes.
/// @return The image.
std::vector<std::byte> png(std::size_t size = 16) { return qvn::testing::logo_image(LogoImage::png, size); }

/// @brief Makes a JPEG.
/// @param size The size in bytes.
/// @return The image.
std::vector<std::byte> jpeg(std::size_t size = 16) { return qvn::testing::logo_image(LogoImage::jpeg, size); }

/// @brief Makes a WebP.
/// @param size The size in bytes.
/// @return The image.
std::vector<std::byte> webp(std::size_t size = 16) { return qvn::testing::logo_image(LogoImage::webp, size); }

/// @brief Makes the identity of a service of the network 8572.
/// @param number The service identifier.
/// @return The identity.
domain::ServiceIdentity service(std::uint16_t number) { return {8572, 203, domain::ServiceId(number)}; }

/// @brief A storage that fails on demand and counts what it is asked.
class FlakyStorage final : public application::LogoStorage {
public:
    /// @brief Makes the storage.
    /// @param held The logos it lists.
    explicit FlakyStorage(std::vector<application::LogoEntry> held = {}) : held_(std::move(held)) {}

    /// @inheritdoc
    std::expected<std::vector<application::LogoEntry>, LogoError> list() const override
    {
        if (list_fails) { return std::unexpected(LogoError::storage); }
        return held_;
    }

    /// @inheritdoc
    std::expected<std::vector<std::byte>, LogoError> read(const domain::ServiceIdentity& identity, LogoKind kind) const override
    {
        ++reads;
        if (read_fails) { return std::unexpected(LogoError::storage); }
        if (vanished) { return std::unexpected(LogoError::absent); }
        // Serves the listed entry; any other service gets a PNG.
        const auto entry = std::ranges::find_if(held_, [&](const application::LogoEntry& held) { return held.service == identity && held.kind == kind; });
        return entry == held_.end() ? png(40) : image_of(entry->kind, entry->size);
    }
    /// @inheritdoc
    std::expected<void, LogoError> write(const domain::ServiceIdentity&, LogoKind, std::span<const std::byte>) override
    {
        if (write_fails) { return std::unexpected(LogoError::storage); }
        return {};
    }
    /// @inheritdoc
    std::expected<void, LogoError> remove(const domain::ServiceIdentity&) override
    {
        if (remove_fails) { return std::unexpected(LogoError::storage); }
        if (vanished) { return std::unexpected(LogoError::absent); }
        return {};
    }

    /// @brief Makes an image of a format.
    /// @param kind The format.
    /// @param size The size in bytes.
    /// @return The image.
    static std::vector<std::byte> image_of(LogoKind kind, std::size_t size)
    {
        switch (kind) {
        case LogoKind::png: return png(size);
        case LogoKind::jpeg: return jpeg(size);
        case LogoKind::webp: return webp(size);
        }
        std::unreachable();
    }

    /// @brief Whether listing fails.
    bool list_fails = false;
    /// @brief Whether reading fails.
    bool read_fails = false;
    /// @brief Whether writing fails.
    bool write_fails = false;
    /// @brief Whether removing fails.
    bool remove_fails = false;
    /// @brief Whether the files are gone.
    bool vanished = false;
    /// @brief The reads made.
    mutable std::atomic<int> reads{0};

private:
    /// @brief The logos it lists.
    std::vector<application::LogoEntry> held_;
};

/// @brief A storage that holds the read of one service until a case lets it go, so that the case can ask other questions meanwhile.
class GatedStorage final : public application::LogoStorage {
public:
    /// @brief Makes the storage.
    /// @param gated The service whose read waits.
    explicit GatedStorage(domain::ServiceIdentity gated) : gated_(gated), released_(release_.get_future().share()) {}

    /// @brief Lets the waiting read go.
    ~GatedStorage() override { let_go(); }

    /// @inheritdoc
    std::expected<std::vector<application::LogoEntry>, LogoError> list() const override { return inner_.list(); }

    /// @inheritdoc
    std::expected<std::vector<std::byte>, LogoError> read(const domain::ServiceIdentity& service, LogoKind kind) const override
    {
        // Only the first read waits.
        if (service == gated_ && armed_.exchange(false)) {
            entered_.set_value();
            static_cast<void>(released_.wait_for(std::chrono::seconds(10)));
        }
        return inner_.read(service, kind);
    }
    /// @inheritdoc
    std::expected<void, LogoError> write(const domain::ServiceIdentity& service, LogoKind kind, std::span<const std::byte> image) override { return inner_.write(service, kind, image); }

    /// @inheritdoc
    std::expected<void, LogoError> remove(const domain::ServiceIdentity& service) override { return inner_.remove(service); }

    /// @brief Makes the next read of the gated service wait.
    /// @return A future that is ready once a read waits.
    std::future<void> arm() { armed_ = true; return entered_.get_future(); }
    /// @brief Lets the waiting read go.
    void let_go() { if (!let_go_) { let_go_ = true; release_.set_value(); } }

    /// @brief The storage the reads go to.
    application::MemoryLogoStorage inner_;

private:
    /// @brief The service whose read waits.
    domain::ServiceIdentity gated_;
    /// @brief Whether the next read of the gated service waits.
    mutable std::atomic<bool> armed_{false};
    /// @brief Whether the waiting read was let go.
    bool let_go_ = false;
    /// @brief Set when a read waits.
    mutable std::promise<void> entered_;
    /// @brief Set to let the waiting read go.
    std::promise<void> release_;
    /// @brief The future of `release_`.
    std::shared_future<void> released_;
};

/// @brief A storage over memory that counts the images it reads and may be changed behind the archive.
class CountingStorage final : public application::LogoStorage {
public:
    /// @inheritdoc
    std::expected<std::vector<application::LogoEntry>, LogoError> list() const override { return inner.list(); }

    /// @inheritdoc
    std::expected<std::vector<std::byte>, LogoError> read(const domain::ServiceIdentity& identity, LogoKind kind) const override
    {
        ++reads;
        return inner.read(identity, kind);
    }

    /// @inheritdoc
    std::expected<void, LogoError> write(const domain::ServiceIdentity& identity, LogoKind kind, std::span<const std::byte> bytes) override { return inner.write(identity, kind, bytes); }

    /// @inheritdoc
    std::expected<void, LogoError> remove(const domain::ServiceIdentity& identity) override { return inner.remove(identity); }

    /// @brief The storage the calls go to.
    application::MemoryLogoStorage inner;
    /// @brief The reads made.
    mutable std::atomic<int> reads{0};
};

/// @brief A storage over memory that runs a hook before each read, which may replace the logo through the archive.
class HookedStorage final : public application::LogoStorage {
public:
    /// @inheritdoc
    std::expected<std::vector<application::LogoEntry>, LogoError> list() const override { return inner.list(); }

    /// @inheritdoc
    std::expected<std::vector<std::byte>, LogoError> read(const domain::ServiceIdentity& identity, LogoKind kind) const override
    {
        if (before_read) { before_read(); }
        return inner.read(identity, kind);
    }

    /// @inheritdoc
    std::expected<void, LogoError> write(const domain::ServiceIdentity& identity, LogoKind kind, std::span<const std::byte> bytes) override { return inner.write(identity, kind, bytes); }

    /// @inheritdoc
    std::expected<void, LogoError> remove(const domain::ServiceIdentity& identity) override { return inner.remove(identity); }

    /// @brief The storage the calls go to.
    application::MemoryLogoStorage inner;
    /// @brief Runs before each read.
    std::function<void()> before_read;
};

} // namespace

TEST_CASE("The format of an image is read from its first bytes whatever it is named", "[logo]")
{
    CHECK(LogoKinds::of(png()) == LogoKind::png);
    CHECK(LogoKinds::of(jpeg()) == LogoKind::jpeg);
    CHECK(LogoKinds::of(webp()) == LogoKind::webp);
    // The four size bytes of a RIFF are not read.
    CHECK(LogoKinds::of(image({0x52, 0x49, 0x46, 0x46, 0xFF, 0xFF, 0xFF, 0xFF, 0x57, 0x45, 0x42, 0x50})) == LogoKind::webp);
}

TEST_CASE("An image that is no PNG, JPEG or WebP is refused, whatever it pretends to be", "[logo]")
{
    CHECK_FALSE(LogoKinds::of(image({0x3C, 0x73, 0x76, 0x67, 0x20, 0x78}, 32)).has_value());
    CHECK_FALSE(LogoKinds::of(image({0x47, 0x49, 0x46, 0x38, 0x39, 0x61}, 32)).has_value());
    // A RIFF container that holds something else.
    CHECK_FALSE(LogoKinds::of(image({0x52, 0x49, 0x46, 0x46, 0, 0, 0, 0, 0x41, 0x56, 0x49, 0x20})).has_value());
    // Signatures cut short.
    CHECK_FALSE(LogoKinds::of(image({0x89, 0x50, 0x4E, 0x47})).has_value());
    CHECK_FALSE(LogoKinds::of(image({0xFF, 0xD8})).has_value());
    CHECK_FALSE(LogoKinds::of(image({0x52, 0x49, 0x46, 0x46, 0, 0, 0, 0, 0x57, 0x45, 0x42})).has_value());
    CHECK_FALSE(LogoKinds::of({}).has_value());
    // A script after a valid signature is not read.
    CHECK(LogoKinds::of(image({0xFF, 0xD8, 0xFF, 0x3C, 0x73, 0x63, 0x72, 0x69, 0x70, 0x74})) == LogoKind::jpeg);
}

TEST_CASE("The extension of a format reads back to the format and no other text does", "[logo]")
{
    for (const auto kind : {LogoKind::png, LogoKind::jpeg, LogoKind::webp}) {
        CHECK(LogoKinds::from_extension(LogoKinds::extension_of(kind)) == kind);
    }
    CHECK_FALSE(LogoKinds::from_extension("svg").has_value());
    CHECK_FALSE(LogoKinds::from_extension("PNG").has_value());
    CHECK_FALSE(LogoKinds::from_extension("").has_value());
    CHECK_FALSE(LogoKinds::from_extension("jpeg").has_value());
}

TEST_CASE("A logo is kept with its version, the first 128 bits of the SHA-256 of its bytes", "[logo]")
{
    application::LogoArchive archive(std::make_unique<application::MemoryLogoStorage>(), std::make_shared<application::SilentDiagnostics>());
    const auto bytes = png(100);
    const auto stored = archive.set(service(1), bytes);

    REQUIRE(stored.has_value());
    CHECK(stored->kind == LogoKind::png);
    CHECK(stored->size == 100);
    CHECK(stored->version.size() == 32);
    const auto digest = application::Sha256::of(bytes);
    std::string expected;
    for (std::size_t at = 0; at < 16; ++at) { expected += "0123456789abcdef"[std::to_integer<unsigned>(digest[at]) >> 4]; expected += "0123456789abcdef"[std::to_integer<unsigned>(digest[at]) & 15]; }
    CHECK(stored->version == expected);

    const auto read = archive.get(service(1));
    REQUIRE(read.has_value());
    CHECK(read->bytes == bytes);
    CHECK(read->info.version == stored->version);
    CHECK(archive.info(service(1))->version == stored->version);
}

TEST_CASE("The version changes with a single byte and with nothing else", "[logo]")
{
    application::LogoArchive archive(std::make_unique<application::MemoryLogoStorage>(), std::make_shared<application::SilentDiagnostics>());
    auto bytes = png(64);
    const auto first = archive.set(service(1), bytes)->version;
    const auto again = archive.set(service(2), bytes)->version;
    bytes.back() = std::byte{0x00};
    const auto changed = archive.set(service(1), bytes)->version;

    CHECK(first == again);
    CHECK(first != changed);
    CHECK(archive.info(service(1))->version == changed);
}

TEST_CASE("An image of exactly the largest size is kept and one byte more is refused", "[logo]")
{
    application::LogoArchive archive(std::make_unique<application::MemoryLogoStorage>(), std::make_shared<application::SilentDiagnostics>());

    CHECK(archive.set(service(1), png(LogoKinds::most_bytes)).has_value());
    CHECK(archive.set(service(2), png(LogoKinds::most_bytes + 1)).error() == LogoError::too_large);
    CHECK(archive.set(service(3), std::vector<std::byte>{}).error() == LogoError::too_large);
    CHECK_FALSE(archive.info(service(2)).has_value());
    CHECK(archive.get(service(1))->bytes.size() == LogoKinds::most_bytes);
}

TEST_CASE("An image of a format the archive does not keep leaves what it held untouched", "[logo]")
{
    application::LogoArchive archive(std::make_unique<application::MemoryLogoStorage>(), std::make_shared<application::SilentDiagnostics>());
    const auto kept = archive.set(service(1), jpeg(30))->version;

    CHECK(archive.set(service(1), image({0x3C, 0x73, 0x76, 0x67}, 40)).error() == LogoError::unsupported);
    CHECK(archive.info(service(1))->version == kept);
}

TEST_CASE("Replacing a logo with an image of another format leaves one logo for the service", "[logo]")
{
    application::LogoArchive archive(std::make_unique<application::MemoryLogoStorage>(), std::make_shared<application::SilentDiagnostics>());
    REQUIRE(archive.set(service(1), png(30)).has_value());
    REQUIRE(archive.set(service(1), webp(50)).has_value());

    CHECK(archive.info(service(1))->kind == LogoKind::webp);
    CHECK(archive.get(service(1))->bytes.size() == 50);
    REQUIRE(archive.remove(service(1)).has_value());
    CHECK(archive.remove(service(1)).error() == LogoError::absent);
}

TEST_CASE("A full archive refuses another service and still takes a replacement, with nothing dropped", "[logo]")
{
    application::LogoArchive archive(std::make_unique<application::MemoryLogoStorage>(), std::make_shared<application::SilentDiagnostics>());
    // Services of two networks, so that every identity is distinct.
    const auto nth = [](std::size_t at) { return domain::ServiceIdentity{static_cast<std::uint16_t>(at / 1024), static_cast<std::uint16_t>(at % 1024), domain::ServiceId(1)}; };
    for (std::size_t at = 0; at < application::LogoCatalogue::most_logos; ++at) { REQUIRE(archive.set(nth(at), png()).has_value()); }

    CHECK(archive.set({9000, 9000, domain::ServiceId(9)}, png()).error() == LogoError::store_full);
    CHECK(archive.set(nth(7), jpeg(48)).has_value());
    CHECK(archive.info(nth(0)).has_value());
    CHECK(archive.info(nth(application::LogoCatalogue::most_logos - 1)).has_value());
    CHECK_FALSE(archive.info({9000, 9000, domain::ServiceId(9)}).has_value());

    REQUIRE(archive.remove(nth(3)).has_value());
    CHECK(archive.set({9000, 9000, domain::ServiceId(9)}, png()).has_value());
}

TEST_CASE("An archive reads what its storage already holds, and a logo of a service no scan lists stays", "[logo]")
{
    auto storage = std::make_unique<FlakyStorage>(std::vector<application::LogoEntry>{{service(1), LogoKind::png, 40}, {service(2), LogoKind::jpeg, 40}});
    application::LogoArchive archive(std::move(storage), std::make_shared<application::SilentDiagnostics>());

    CHECK(archive.info(service(1))->kind == LogoKind::png);
    CHECK(archive.info(service(2))->kind == LogoKind::jpeg);
    CHECK_FALSE(archive.info(service(3)).has_value());
}

TEST_CASE("A storage that cannot be listed leaves an empty archive that still works", "[logo]")
{
    auto storage = std::make_unique<FlakyStorage>();
    storage->list_fails = true;
    application::LogoArchive archive(std::move(storage), std::make_shared<application::SilentDiagnostics>());

    CHECK_FALSE(archive.info(service(1)).has_value());
    CHECK(archive.get(service(1)).error() == LogoError::absent);
    CHECK(archive.set(service(1), png()).has_value());
}

TEST_CASE("A failed write leaves the archive as it was and says the storage failed", "[logo]")
{
    auto storage = std::make_unique<FlakyStorage>();
    auto* flaky = storage.get();
    application::LogoArchive archive(std::move(storage), std::make_shared<application::SilentDiagnostics>());
    REQUIRE(archive.set(service(1), png()).has_value());
    flaky->write_fails = true;

    CHECK(archive.set(service(1), jpeg(32)).error() == LogoError::storage);
    CHECK(archive.set(service(2), png()).error() == LogoError::storage);
    CHECK(archive.info(service(1))->kind == LogoKind::png);
    CHECK_FALSE(archive.info(service(2)).has_value());
}

TEST_CASE("A file that vanished under the archive is dropped from it and the storage fault is reported", "[logo]")
{
    auto storage = std::make_unique<FlakyStorage>(std::vector<application::LogoEntry>{{service(1), LogoKind::png, 40}, {service(2), LogoKind::png, 40}});
    auto* flaky = storage.get();
    application::LogoArchive archive(std::move(storage), std::make_shared<application::SilentDiagnostics>());

    flaky->vanished = true;
    CHECK(archive.get(service(1)).error() == LogoError::absent);
    CHECK_FALSE(archive.info(service(1)).has_value());
    flaky->vanished = false;
    flaky->read_fails = true;
    CHECK(archive.get(service(2)).error() == LogoError::storage);
    // Never read, it has no version while reads fail.
    CHECK_FALSE(archive.info(service(2)).has_value());
    flaky->read_fails = false;
    CHECK(archive.info(service(2)).has_value());
    CHECK(archive.remove(service(2)).has_value());
}

TEST_CASE("Removing a logo the storage cannot remove keeps it, and one it already lost is forgotten", "[logo]")
{
    auto storage = std::make_unique<FlakyStorage>(std::vector<application::LogoEntry>{{service(1), LogoKind::png, 40}, {service(2), LogoKind::png, 40}});
    auto* flaky = storage.get();
    application::LogoArchive archive(std::move(storage), std::make_shared<application::SilentDiagnostics>());

    flaky->remove_fails = true;
    CHECK(archive.remove(service(1)).error() == LogoError::storage);
    CHECK(archive.info(service(1)).has_value());
    flaky->remove_fails = false;
    flaky->vanished = true;
    CHECK(archive.remove(service(2)).has_value());
    CHECK_FALSE(archive.info(service(2)).has_value());
}

TEST_CASE("The version is read once for a logo the archive found on disk, when the first question asks for it", "[logo]")
{
    auto storage = std::make_unique<FlakyStorage>(std::vector<application::LogoEntry>{{service(1), LogoKind::png, 40}});
    auto* flaky = storage.get();
    application::LogoArchive archive(std::move(storage), std::make_shared<application::SilentDiagnostics>());

    CHECK(flaky->reads == 0);
    const auto first = archive.info(service(1));
    CHECK(flaky->reads == 1);
    const auto second = archive.info(service(1));
    REQUIRE(first.has_value());
    CHECK(first->version == second->version);
    CHECK(first->version.size() == 32);
    CHECK(flaky->reads == 1);
}

TEST_CASE("The archive reads no image when it opens, and each logo is read once however many questions follow", "[logo][performance]")
{
    constexpr std::uint16_t logos = 300;
    constexpr std::uint16_t extra = logos + 1;
    std::vector<application::LogoEntry> held;
    for (std::uint16_t at = 1; at <= logos; ++at) { held.push_back({service(at), LogoKind::png, 40}); }
    auto storage = std::make_unique<FlakyStorage>(std::move(held));
    auto* flaky = storage.get();

    application::LogoArchive archive(std::move(storage), std::make_shared<application::SilentDiagnostics>());

    REQUIRE(flaky->reads == 0);
    std::set<std::string> versions;
    for (int round = 0; round < 3; ++round) {
        for (std::uint16_t at = 1; at <= logos; ++at) {
            const auto known = archive.info(service(at));
            REQUIRE(known.has_value());
            versions.insert(known->version);
        }
        CHECK_FALSE(archive.info(service(extra)).has_value());
    }
    CHECK(versions.size() == 1);
    CHECK(flaky->reads == logos);
    REQUIRE(archive.set(service(extra), png(60)).has_value());
    CHECK(archive.info(service(extra)).has_value());
    CHECK(flaky->reads == logos);
}

TEST_CASE("A logo whose image cannot be read when it is asked for is read again by the next question, once the storage recovers, and the others are not", "[logo][performance]")
{
    auto storage = std::make_unique<FlakyStorage>(std::vector<application::LogoEntry>{{service(1), LogoKind::png, 40}, {service(2), LogoKind::png, 40}});
    auto* flaky = storage.get();
    flaky->read_fails = true;
    application::LogoArchive archive(std::move(storage), std::make_shared<application::SilentDiagnostics>());
    REQUIRE(flaky->reads == 0);

    CHECK_FALSE(archive.info(service(1)).has_value());
    CHECK(flaky->reads == 1);
    flaky->read_fails = false;
    const auto recovered = archive.info(service(1));
    REQUIRE(recovered.has_value());
    CHECK(flaky->reads == 2);
    CHECK(archive.info(service(1))->version == recovered->version);
    CHECK(flaky->reads == 2);
    CHECK(archive.info(service(2)).has_value());
    CHECK(flaky->reads == 3);
}

TEST_CASE("Readers and writers on one archive never see half a logo", "[logo][concurrency]")
{
    application::LogoArchive archive(std::make_unique<application::MemoryLogoStorage>(), std::make_shared<application::SilentDiagnostics>());
    const auto first = png(200);
    const auto second = jpeg(300);
    REQUIRE(archive.set(service(1), first).has_value());
    std::atomic<bool> stop{false};
    std::atomic<int> torn{0};

    std::vector<std::jthread> threads;
    for (int reader = 0; reader < 3; ++reader) {
        threads.emplace_back([&] {
            while (!stop) {
                if (const auto held = archive.get(service(1)); held && held->bytes != first && held->bytes != second) { ++torn; }
                if (const auto held = archive.info(service(1)); held && held->size != 200 && held->size != 300) { ++torn; }
            }
        });
    }
    threads.emplace_back([&] {
        for (int round = 0; round < 400; ++round) { (void)archive.set(service(1), round % 2 == 0 ? second : first); }
        stop = true;
    });
    threads.clear();

    CHECK(torn == 0);
}

TEST_CASE("The archive writes what it keeps at Info, what it refuses at Debug and every fault of its storage at Warning, with no identity or path", "[logo][logging]")
{
    auto diagnostics = std::make_shared<qvn::testing::RecordingDiagnostics>();
    diagnostics->take_from(application::DiagnosticLevel::trace);
    auto storage = std::make_unique<FlakyStorage>(std::vector<application::LogoEntry>{{service(7), LogoKind::png, 40}});
    auto* flaky = storage.get();
    application::LogoArchive archive(std::move(storage), diagnostics);
    using application::DiagnosticLevel;

    CHECK(diagnostics->count(DiagnosticLevel::info, "logo.opened") == 1);
    REQUIRE(archive.set(service(1), png()).has_value());
    CHECK(diagnostics->count(DiagnosticLevel::info, "logo.stored") == 1);
    CHECK(archive.set(service(1), std::vector<std::byte>{}).error() == LogoError::too_large);
    CHECK(archive.set(service(1), image({0x3C, 0x73}, 20)).error() == LogoError::unsupported);
    CHECK(diagnostics->count(DiagnosticLevel::debug, "logo.refused") == 2);
    flaky->write_fails = true;
    CHECK(archive.set(service(2), png()).error() == LogoError::storage);
    flaky->read_fails = true;
    CHECK(archive.get(service(7)).error() == LogoError::storage);
    flaky->remove_fails = true;
    CHECK(archive.remove(service(7)).error() == LogoError::storage);
    CHECK(diagnostics->count(DiagnosticLevel::warning, "logo.write_failed") == 1);
    CHECK(diagnostics->count(DiagnosticLevel::warning, "logo.read_failed") == 1);
    CHECK(diagnostics->count(DiagnosticLevel::warning, "logo.remove_failed") == 1);
    CHECK(diagnostics->count(DiagnosticLevel::error) == 0);
    for (const auto& line : diagnostics->lines()) {
        INFO(line.message);
        CHECK(line.message.find("8572") == std::string::npos);
        CHECK(line.message.find("203") == std::string::npos);
    }
}

TEST_CASE("A storage that cannot be listed is a warning and the archive starts empty", "[logo][logging]")
{
    auto diagnostics = std::make_shared<qvn::testing::RecordingDiagnostics>();
    auto storage = std::make_unique<FlakyStorage>();
    storage->list_fails = true;

    const application::LogoArchive archive(std::move(storage), diagnostics);

    CHECK(diagnostics->count(application::DiagnosticLevel::warning, "logo.list_failed") == 1);
    CHECK(diagnostics->count(application::DiagnosticLevel::info, "logo.opened") == 0);
}

TEST_CASE("The version a read gave is kept, so a later question about the logo reads nothing", "[logo][performance]")
{
    auto storage = std::make_unique<FlakyStorage>(std::vector<application::LogoEntry>{{service(1), LogoKind::png, 40}});
    auto* flaky = storage.get();
    application::LogoArchive archive(std::move(storage), std::make_shared<application::SilentDiagnostics>());

    REQUIRE(flaky->reads == 0);
    const auto first = archive.get(service(1));
    const auto second = archive.get(service(1));

    REQUIRE(first.has_value());
    CHECK(first->info.version == second->info.version);
    CHECK(flaky->reads == 2);
    CHECK(archive.info(service(1))->version == first->info.version);
    CHECK(flaky->reads == 2);
}

TEST_CASE("An archive of the most logos a catalogue holds opens without reading one image and still knows that it is full", "[logo][performance]")
{
    auto storage = std::make_unique<CountingStorage>();
    auto* counting = storage.get();
    const auto bytes = png(40);
    for (std::size_t at = 0; at < application::LogoCatalogue::most_logos; ++at) {
        REQUIRE(counting->inner.write(service(static_cast<std::uint16_t>(at + 1)), LogoKind::png, bytes).has_value());
    }
    auto diagnostics = std::make_shared<qvn::testing::RecordingDiagnostics>();
    diagnostics->take_from(application::DiagnosticLevel::trace);

    application::LogoArchive archive(std::move(storage), diagnostics);

    REQUIRE(counting->reads == 0);
    CHECK(diagnostics->count(application::DiagnosticLevel::info, "logo.opened") == 1);
    CHECK(archive.set(service(5000), png()).error() == LogoError::store_full);
    CHECK(counting->reads == 0);
    REQUIRE(archive.info(service(7)).has_value());
    CHECK(counting->reads == 1);
    REQUIRE(archive.info(service(7)).has_value());
    CHECK(counting->reads == 1);
}

TEST_CASE("The version is that of the image the storage holds when it is first asked for, and a file that changes size is versioned again", "[logo]")
{
    auto storage = std::make_unique<CountingStorage>();
    auto* counting = storage.get();
    const auto before = png(40);
    auto after = before;
    after.back() ^= std::byte{0x01};
    const auto longer = png(60);
    REQUIRE(counting->inner.write(service(1), LogoKind::png, before).has_value());
    application::LogoArchive archive(std::move(storage), std::make_shared<application::SilentDiagnostics>());
    REQUIRE(counting->inner.write(service(1), LogoKind::png, after).has_value());

    application::LogoArchive scratch(std::make_unique<application::MemoryLogoStorage>(), std::make_shared<application::SilentDiagnostics>());
    const auto version_before = scratch.set(service(1), before)->version;
    const auto version_after = scratch.set(service(1), after)->version;
    const auto version_longer = scratch.set(service(1), longer)->version;
    REQUIRE(version_before != version_after);

    const auto asked = archive.info(service(1));
    REQUIRE(asked.has_value());
    CHECK(asked->version == version_after);
    CHECK(asked->version != version_before);

    REQUIRE(counting->inner.write(service(1), LogoKind::png, longer).has_value());
    const auto grown = archive.get(service(1));
    REQUIRE(grown.has_value());
    CHECK(grown->info.size == 60);
    CHECK(grown->info.version == version_longer);
    CHECK(archive.info(service(1))->version == version_longer);
}

TEST_CASE("A logo replaced behind the archive by an image of the same size gets the version of the new image at the next read, and a Debug line says so", "[logo]")
{
    auto storage = std::make_unique<CountingStorage>();
    auto* counting = storage.get();
    const auto before = png(40);
    auto after = before;
    after.back() ^= std::byte{0x01};
    REQUIRE(counting->inner.write(service(1), LogoKind::png, before).has_value());
    auto diagnostics = std::make_shared<qvn::testing::RecordingDiagnostics>();
    diagnostics->take_from(application::DiagnosticLevel::debug);
    application::LogoArchive archive(std::move(storage), diagnostics);
    application::LogoArchive scratch(std::make_unique<application::MemoryLogoStorage>(), std::make_shared<application::SilentDiagnostics>());
    const auto version_before = scratch.set(service(1), before)->version;
    const auto version_after = scratch.set(service(1), after)->version;
    REQUIRE(version_before != version_after);
    REQUIRE(archive.get(service(1))->info.version == version_before);

    REQUIRE(counting->inner.write(service(1), LogoKind::png, after).has_value());
    const auto read = archive.get(service(1));

    REQUIRE(read.has_value());
    CHECK(read->bytes == after);
    CHECK(read->info.version == version_after);
    CHECK(archive.info(service(1))->version == version_after);
    CHECK(diagnostics->count(application::DiagnosticLevel::debug, "logo.version_retaken") == 1);
}

TEST_CASE("A read made while the logo is replaced by an image of the same size never gives the version of one image with the bytes of the other", "[logo][concurrency]")
{
    const auto first = png(100);
    auto second = first;
    second.back() ^= std::byte{0x01};
    application::LogoArchive scratch(std::make_unique<application::MemoryLogoStorage>(), std::make_shared<application::SilentDiagnostics>());
    const auto version_first = scratch.set(service(1), first)->version;
    const auto version_second = scratch.set(service(1), second)->version;
    REQUIRE(version_first != version_second);
    application::LogoArchive archive(std::make_unique<application::MemoryLogoStorage>(), std::make_shared<application::SilentDiagnostics>());
    REQUIRE(archive.set(service(1), first).has_value());
    std::atomic<bool> stop{false};
    std::atomic<int> torn{0};
    std::atomic<int> reads{0};

    {
        std::vector<std::jthread> threads;
        for (int reader = 0; reader < 3; ++reader) {
            threads.emplace_back([&] {
                while (!stop) {
                    const auto held = archive.get(service(1));
                    if (!held) { ++torn; continue; }
                    const auto& expected = held->bytes == first ? version_first : version_second;
                    if (held->info.version != expected || (held->bytes != first && held->bytes != second)) { ++torn; }
                    ++reads;
                }
            });
        }
        threads.emplace_back([&] {
            static_cast<void>(qvn::testing::eventually([&] { return reads.load() >= 10; }));
            for (int round = 0; round < 400; ++round) {
                if (!archive.set(service(1), round % 2 == 0 ? second : first)) { ++torn; }
            }
            stop = true;
        });
    }

    CHECK(reads >= 10);
    CHECK(torn == 0);
}

TEST_CASE("A read that meets the replacement of its logo by another format finds the new logo, not an absence", "[logo][concurrency]")
{
    auto storage = std::make_unique<GatedStorage>(service(1));
    auto* gated = storage.get();
    const auto first = png(40);
    REQUIRE(gated->inner_.write(service(1), LogoKind::png, first).has_value());
    application::LogoArchive archive(std::move(storage), std::make_shared<application::SilentDiagnostics>());
    auto entered = gated->arm();
    auto slow = std::async(std::launch::async, [&] { return archive.get(service(1)); });
    REQUIRE(entered.wait_for(std::chrono::seconds(10)) == std::future_status::ready);

    const auto second = jpeg(60);
    REQUIRE(archive.set(service(1), second).has_value());
    gated->let_go();
    const auto read = slow.get();

    REQUIRE(read.has_value());
    CHECK(read->info.kind == LogoKind::jpeg);
    CHECK(read->bytes == second);
    CHECK(archive.info(service(1))->kind == LogoKind::jpeg);
}

TEST_CASE("A read of a logo that was removed while its image was read is an absence and leaves no holding", "[logo][concurrency]")
{
    auto storage = std::make_unique<GatedStorage>(service(1));
    auto* gated = storage.get();
    const auto first = png(40);
    REQUIRE(gated->inner_.write(service(1), LogoKind::png, first).has_value());
    application::LogoArchive archive(std::move(storage), std::make_shared<application::SilentDiagnostics>());
    auto entered = gated->arm();
    auto slow = std::async(std::launch::async, [&] { return archive.get(service(1)); });
    REQUIRE(entered.wait_for(std::chrono::seconds(10)) == std::future_status::ready);

    REQUIRE(archive.remove(service(1)).has_value());
    gated->let_go();
    const auto read = slow.get();

    REQUIRE_FALSE(read.has_value());
    CHECK(read.error() == LogoError::absent);
    CHECK_FALSE(archive.info(service(1)).has_value());
}

TEST_CASE("A read that meets a replacement at every try gives up with a storage refusal and a warning, never with an absence", "[logo][concurrency][logging]")
{
    auto storage = std::make_unique<HookedStorage>();
    auto* hooked = storage.get();
    const auto first = png(40);
    const auto second = jpeg(40);
    REQUIRE(hooked->inner.write(service(1), LogoKind::png, first).has_value());
    auto diagnostics = std::make_shared<qvn::testing::RecordingDiagnostics>();
    application::LogoArchive archive(std::move(storage), diagnostics);
    unsigned replacements = 0;
    hooked->before_read = [&] {
        ++replacements;
        static_cast<void>(archive.set(service(1), replacements % 2 == 0 ? first : second));
    };

    const auto read = archive.get(service(1));

    REQUIRE_FALSE(read.has_value());
    CHECK(read.error() == LogoError::storage);
    CHECK(replacements == application::LogoArchive::most_reads);
    CHECK(diagnostics->count(application::DiagnosticLevel::warning, "logo.contended") == 1);
    CHECK(diagnostics->count(application::DiagnosticLevel::warning, "logo.file_missing") == 0);
    hooked->before_read = nullptr;
    CHECK(archive.get(service(1)).has_value());
    CHECK(archive.info(service(1)).has_value());
}

TEST_CASE("A read that meets a few replacements follows them and gives the logo it ends on", "[logo][concurrency]")
{
    auto storage = std::make_unique<HookedStorage>();
    auto* hooked = storage.get();
    const auto first = png(40);
    const auto second = jpeg(40);
    REQUIRE(hooked->inner.write(service(1), LogoKind::png, first).has_value());
    application::LogoArchive archive(std::move(storage), std::make_shared<application::SilentDiagnostics>());
    unsigned replacements = 0;
    hooked->before_read = [&] {
        if (replacements >= 5) { return; }
        ++replacements;
        static_cast<void>(archive.set(service(1), replacements % 2 == 0 ? first : second));
    };

    const auto read = archive.get(service(1));

    REQUIRE(read.has_value());
    CHECK(replacements == 5);
    CHECK(read->info.kind == LogoKind::jpeg);
    CHECK(read->bytes == second);
    CHECK(read->info.version == archive.info(service(1))->version);
}

TEST_CASE("A storage that fails again and again is warned of five times a minute, and the rest are held back", "[logo][logging]")
{
    auto diagnostics = std::make_shared<qvn::testing::RecordingDiagnostics>();
    auto storage = std::make_unique<FlakyStorage>();
    storage->write_fails = true;
    application::LogoArchive archive(std::move(storage), diagnostics);

    for (unsigned attempt = 0; attempt < 20; ++attempt) { CHECK(archive.set(service(1), png()).error() == LogoError::storage); }

    CHECK(diagnostics->count(application::DiagnosticLevel::warning, "logo.write_failed") == application::LogoArchive::warnings_per_minute);
    CHECK(diagnostics->count(application::DiagnosticLevel::warning) == application::LogoArchive::warnings_per_minute);
    CHECK(diagnostics->count(application::DiagnosticLevel::error) == 0);
}

TEST_CASE("A slow read of one logo delays no other question about the archive", "[logo][concurrency]")
{
    auto storage = std::make_unique<GatedStorage>(service(1));
    auto* gated = storage.get();
    const auto first = png(40);
    const auto second = png(50);
    REQUIRE(gated->inner_.write(service(1), LogoKind::png, std::as_bytes(std::span(first))).has_value());
    REQUIRE(gated->inner_.write(service(2), LogoKind::png, std::as_bytes(std::span(second))).has_value());
    application::LogoArchive archive(std::move(storage), std::make_shared<application::SilentDiagnostics>());
    auto entered = gated->arm();
    auto slow = std::async(std::launch::async, [&] { return archive.get(service(1)); });
    REQUIRE(entered.wait_for(std::chrono::seconds(10)) == std::future_status::ready);

    const auto image = png(60);
    auto questions = std::async(std::launch::async, [&] {
        const auto info = archive.info(service(2));
        const auto read = archive.get(service(2));
        const auto set = archive.set(service(3), std::as_bytes(std::span(image)));
        const auto removed = archive.remove(service(2));
        return info.has_value() && read.has_value() && set.has_value() && removed.has_value();
    });
    const bool answered = questions.wait_for(std::chrono::seconds(10)) == std::future_status::ready;
    gated->let_go();

    REQUIRE(answered);
    CHECK(questions.get());
    CHECK(slow.get().has_value());
    CHECK(archive.info(service(3))->size == 60);
}

TEST_CASE("A logo the storage lists but has lost is dropped by the first question about it and takes no place after that", "[logo]")
{
    auto storage = std::make_unique<FlakyStorage>(std::vector<application::LogoEntry>{{service(1), LogoKind::png, 40}, {service(2), LogoKind::png, 40}});
    auto* flaky = storage.get();
    flaky->vanished = true;
    auto diagnostics = std::make_shared<qvn::testing::RecordingDiagnostics>();
    application::LogoArchive archive(std::move(storage), diagnostics);

    CHECK(flaky->reads == 0);
    CHECK_FALSE(archive.info(service(1)).has_value());
    CHECK(archive.get(service(2)).error() == LogoError::absent);
    CHECK(flaky->reads == 2);
    CHECK_FALSE(archive.info(service(1)).has_value());
    CHECK(archive.get(service(2)).error() == LogoError::absent);
    CHECK(flaky->reads == 2);
    CHECK(diagnostics->count(application::DiagnosticLevel::warning, "logo.file_missing") == 2);
    flaky->vanished = false;
    for (std::size_t at = 0; at < application::LogoCatalogue::most_logos; ++at) {
        REQUIRE(archive.set({1, static_cast<std::uint16_t>(at), domain::ServiceId(1)}, png()).has_value());
    }
    CHECK(archive.set(service(9), png()).error() == LogoError::store_full);
}

TEST_CASE("A question about a logo whose last read failed drops it once the image is gone", "[logo]")
{
    auto storage = std::make_unique<FlakyStorage>(std::vector<application::LogoEntry>{{service(1), LogoKind::png, 40}});
    auto* flaky = storage.get();
    flaky->read_fails = true;
    auto diagnostics = std::make_shared<qvn::testing::RecordingDiagnostics>();
    application::LogoArchive archive(std::move(storage), diagnostics);
    CHECK_FALSE(archive.info(service(1)).has_value());
    REQUIRE(flaky->reads == 1);

    flaky->read_fails = false;
    flaky->vanished = true;
    CHECK_FALSE(archive.info(service(1)).has_value());
    CHECK(flaky->reads == 2);
    CHECK_FALSE(archive.info(service(1)).has_value());
    CHECK(archive.get(service(1)).error() == LogoError::absent);
    CHECK(flaky->reads == 2);
    CHECK(diagnostics->count(application::DiagnosticLevel::warning, "logo.file_missing") == 1);
}

TEST_CASE("The cap of warnings opens again after a minute, and the archive tells how many it held back", "[logo][logging]")
{
    auto diagnostics = std::make_shared<qvn::testing::RecordingDiagnostics>();
    diagnostics->take_from(application::DiagnosticLevel::debug);
    auto clock = std::make_shared<qvn::testing::ManualSteadyClock>();
    auto storage = std::make_unique<FlakyStorage>();
    storage->write_fails = true;
    application::LogoArchive archive(std::move(storage), diagnostics, clock);

    for (unsigned attempt = 0; attempt < 20; ++attempt) { CHECK(archive.set(service(1), png()).error() == LogoError::storage); }
    CHECK(diagnostics->count(application::DiagnosticLevel::warning, "logo.write_failed") == application::LogoArchive::warnings_per_minute);
    clock->advance(std::chrono::seconds(59));
    CHECK(archive.set(service(1), png()).error() == LogoError::storage);
    CHECK(diagnostics->count(application::DiagnosticLevel::warning, "logo.write_failed") == application::LogoArchive::warnings_per_minute);

    clock->advance(std::chrono::seconds(2));
    CHECK(archive.set(service(1), png()).error() == LogoError::storage);
    CHECK(diagnostics->count(application::DiagnosticLevel::warning, "logo.write_failed") == application::LogoArchive::warnings_per_minute + 1);
    CHECK(diagnostics->count(application::DiagnosticLevel::debug, "logo.warnings_capped") == 1);
}