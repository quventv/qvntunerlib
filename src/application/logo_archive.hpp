#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <format>
#include <expected>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "application/diagnostics.hpp"
#include "application/rate_window.hpp"
#include "application/steady_clock.hpp"
#include "domain/service_identity.hpp"

namespace qvn::application {

/// @brief Names the image formats the archive keeps, as the first bytes of an image tell them.
enum class LogoKind : std::uint8_t {
    /// @brief PNG.
    png,
    /// @brief JPEG.
    jpeg,
    /// @brief WebP.
    webp,
};

/// @brief Reads and writes what the archive knows of an image format.
class LogoKinds final {
public:
    /// @brief The most bytes a logo holds.
    static constexpr std::size_t most_bytes = std::size_t{256} * 1024;

    /// @brief Tells the format of an image from its first bytes.
    /// @param image The image.
    /// @return The format, or nothing for any other image, whatever its name says.
    [[nodiscard]] static std::optional<LogoKind> of(std::span<const std::byte> image) noexcept;

    /// @brief Gets the extension of the file of a format.
    /// @param kind The format.
    /// @return `png`, `jpg` or `webp`, with static storage.
    [[nodiscard]] static std::string_view extension_of(LogoKind kind) noexcept;

    /// @brief Gets the format of an extension.
    /// @param extension The extension, as `extension_of` writes it.
    /// @return The format, or nothing for any other text.
    [[nodiscard]] static std::optional<LogoKind> from_extension(std::string_view extension) noexcept;

    /// @brief Gets the media type of a format.
    /// @param kind The format.
    /// @return `image/png`, `image/jpeg` or `image/webp`, with static storage.
    [[nodiscard]] static std::string_view media_type_of(LogoKind kind) noexcept;
};

/// @brief What the archive says of the logo of a service.
struct LogoInfo {
    /// @brief The format.
    LogoKind kind;
    /// @brief The bytes of the image.
    std::size_t size;
    /// @brief The first 128 bits of the SHA-256 of the image as 32 lowercase hexadecimal digits; a validator of caches, no guarantee of security.
    std::string version;
};

/// @brief A logo with its image.
struct StoredLogo {
    /// @brief What the archive says of it.
    LogoInfo info;
    /// @brief The image.
    std::vector<std::byte> bytes;
};

/// @brief Names why the archive refused or could not do what was asked.
enum class LogoError {
    /// @brief The archive holds no logo for the service.
    absent,
    /// @brief The image is empty or longer than `LogoKinds::most_bytes`.
    too_large,
    /// @brief The image is no PNG, JPEG or WebP.
    unsupported,
    /// @brief The catalogue holds `LogoCatalogue::most_logos` logos for other services.
    store_full,
    /// @brief The storage failed.
    storage,
};

/// @brief Gets the stable code of a refusal of the archive.
/// @param error The refusal.
/// @return The code of the native interface, with static storage.
[[nodiscard]] constexpr std::string_view code_of(LogoError error) noexcept
{
    switch (error) {
    case LogoError::absent: return "logo.absent";
    case LogoError::too_large: return "logo.too_large";
    case LogoError::unsupported: return "logo.unsupported";
    case LogoError::store_full: return "logo.store_full";
    case LogoError::storage: return "tuner.failed";
    }
    std::unreachable();
}

/// @brief One logo as the storage holds it, without its image.
struct LogoEntry {
    /// @brief The service.
    domain::ServiceIdentity service;
    /// @brief The format.
    LogoKind kind;
    /// @brief The bytes of the image.
    std::size_t size;
};

/// @brief Where the images of the logos are kept; one image for each service.
class LogoStorage {
public:
    /// @brief Destroys the storage.
    virtual ~LogoStorage() = default;

    /// @brief Lists what the storage holds.
    /// @return The entries, in any order, or `LogoError::storage`.
    [[nodiscard]] virtual std::expected<std::vector<LogoEntry>, LogoError> list() const = 0;

    /// @brief Reads the image of a service.
    /// @param service The service.
    /// @param kind The format the storage holds it in.
    /// @return The bytes, or `LogoError::absent` or `LogoError::storage`.
    [[nodiscard]] virtual std::expected<std::vector<std::byte>, LogoError> read(const domain::ServiceIdentity& service, LogoKind kind) const = 0;

    /// @brief Stores the image of a service in place of the one it holds, which is gone once this returns.
    /// @param service The service.
    /// @param kind The format of the image.
    /// @param image The image.
    /// @return Nothing, or `LogoError::storage`; a failure leaves the image the storage held.
    [[nodiscard]] virtual std::expected<void, LogoError> write(const domain::ServiceIdentity& service, LogoKind kind, std::span<const std::byte> image) = 0;

    /// @brief Removes the image of a service.
    /// @param service The service.
    /// @return Nothing, `LogoError::absent` when it held none, or `LogoError::storage`.
    [[nodiscard]] virtual std::expected<void, LogoError> remove(const domain::ServiceIdentity& service) = 0;

protected:
    /// @brief Only a derived class makes a storage.
    LogoStorage() = default;
    /// @brief Makes a storage as a copy of another, for a derived class.
    /// @param other The storage to copy.
    LogoStorage(const LogoStorage& other) = default;
    /// @brief Copies another storage into this one, for a derived class.
    /// @param other The storage to copy.
    /// @return This storage.
    LogoStorage& operator=(const LogoStorage& other) = default;
};

/// @brief Keeps the images in memory, for a session with no data folder.
class MemoryLogoStorage final : public LogoStorage {
public:
    /// @inheritdoc
    [[nodiscard]] std::expected<std::vector<LogoEntry>, LogoError> list() const override;
    /// @inheritdoc
    [[nodiscard]] std::expected<std::vector<std::byte>, LogoError> read(const domain::ServiceIdentity& service, LogoKind kind) const override;
    /// @inheritdoc
    [[nodiscard]] std::expected<void, LogoError> write(const domain::ServiceIdentity& service, LogoKind kind, std::span<const std::byte> image) override;
    /// @inheritdoc
    [[nodiscard]] std::expected<void, LogoError> remove(const domain::ServiceIdentity& service) override;

private:
    /// @brief One image the storage holds.
    struct Held {
        /// @brief The format.
        LogoKind kind;
        /// @brief The image.
        std::vector<std::byte> image;
    };

    /// @brief Guards the table.
    mutable std::mutex mutex_;
    /// @brief The images, by service.
    std::map<domain::ServiceIdentity, Held> held_;
};

/// @brief What a frontend and a session ask of the logos: read, set and remove the logo of a service.
/// @details One interface for the archive of a session and for the doubles of the tests of the routes; every member is safe to call from any thread.
class LogoCatalogue {
public:
    /// @brief The most logos a catalogue holds, one for each service.
    static constexpr std::size_t most_logos = 2048;

    /// @brief Destroys the catalogue.
    virtual ~LogoCatalogue() = default;

    /// @brief Gets a logo.
    /// @param service The service.
    /// @return The logo, `LogoError::absent` or `LogoError::storage`.
    [[nodiscard]] virtual std::expected<StoredLogo, LogoError> get(const domain::ServiceIdentity& service) const = 0;

    /// @brief Says what the catalogue holds for a service, without the image.
    /// @param service The service.
    /// @return The information, or nothing when it holds no logo for the service or cannot read it.
    [[nodiscard]] virtual std::optional<LogoInfo> info(const domain::ServiceIdentity& service) const = 0;

    /// @brief Sets the logo of a service, replacing the one it holds.
    /// @param service The service.
    /// @param image The image.
    /// @return What the catalogue now holds, `LogoError::too_large` for an empty image or one over `LogoKinds::most_bytes`,
    /// `LogoError::unsupported` for any other format, `LogoError::store_full` when `most_logos` logos of other services are held,
    /// or `LogoError::storage`.
    [[nodiscard]] virtual std::expected<LogoInfo, LogoError> set(const domain::ServiceIdentity& service, std::span<const std::byte> image) = 0;

    /// @brief Removes the logo of a service.
    /// @param service The service.
    /// @return Nothing, `LogoError::absent` or `LogoError::storage`.
    [[nodiscard]] virtual std::expected<void, LogoError> remove(const domain::ServiceIdentity& service) = 0;

protected:
    /// @brief Only a derived class makes a catalogue.
    LogoCatalogue() = default;
    /// @brief Makes a catalogue as a copy of another, for a derived class.
    /// @param other The catalogue to copy.
    LogoCatalogue(const LogoCatalogue& other) = default;
    /// @brief Copies another catalogue into this one, for a derived class.
    /// @param other The catalogue to copy.
    /// @return This catalogue.
    LogoCatalogue& operator=(const LogoCatalogue& other) = default;
};

/// @brief Applies the rules of the logos over a storage: what an image may be, how many are kept and what they are called.
/// @details Opening the archive lists the storage and reads no image. The version of a logo is computed from its image the first time the
/// logo is asked for, or when it is set, and is kept until the logo changes, so a later question about it reads nothing. A logo the
/// storage listed and has lost is dropped by the first question about it, and takes a place of the catalogue until then; a failed read is
/// retried by the next question. The storage is never touched while the mutex of the archive is held, which guards only the table of what is
/// kept, so a slow read of one image delays no other question; setting and removing take turns on a second mutex, which keeps the
/// count of logos and the order of writes exact.
class LogoArchive final : public LogoCatalogue {
public:
    /// @brief The most warnings the archive writes in a minute; the rest are counted and told at Debug.
    static constexpr unsigned warnings_per_minute = 5;

    /// @brief The most times a read asks again because the logo was replaced while its image was read; each time another set has finished,
    /// so a read that reaches it says that it gave up with `LogoError::storage` and a Warning, and never that the logo is absent.
    static constexpr unsigned most_reads = 64;

    /// @brief Opens the archive over a storage and lists what it holds.
    /// @param storage Where the images are; it is owned and not null. A storage that cannot be listed leaves an archive of no logo; no
    /// image it lists is read here.
    /// @param diagnostics Takes the lines of the archive: reads at Trace, what it keeps and drops at Debug and Info, a refusal that
    /// needs a person and every fault of the storage at Warning; not null.
    /// @param clock The clock the cap of warnings is measured on; not null.
    /// @pre None of the arguments is null.
    LogoArchive(std::unique_ptr<LogoStorage> storage, std::shared_ptr<Diagnostics> diagnostics,
        std::shared_ptr<const SteadyClock> clock = std::make_shared<SystemSteadyClock>());

    /// @inheritdoc
    [[nodiscard]] std::expected<StoredLogo, LogoError> get(const domain::ServiceIdentity& service) const override;
    /// @inheritdoc
    [[nodiscard]] std::optional<LogoInfo> info(const domain::ServiceIdentity& service) const override;
    /// @inheritdoc
    [[nodiscard]] std::expected<LogoInfo, LogoError> set(const domain::ServiceIdentity& service, std::span<const std::byte> image) override;
    /// @inheritdoc
    [[nodiscard]] std::expected<void, LogoError> remove(const domain::ServiceIdentity& service) override;

private:
    /// @brief What the archive knows of the logo of one service.
    struct Held {
        /// @brief The format.
        LogoKind kind;
        /// @brief The bytes of the image.
        std::size_t size;
        /// @brief The version of the image; empty until the image is first read or set.
        std::string version;
        /// @brief Tells one holding of a service from the next, so that an answer made on an older one is not written over a newer.
        std::uint64_t generation;
    };

    /// @brief Copies what the archive holds for a service.
    /// @param service The service.
    /// @return The holding, or nothing when the archive holds none.
    [[nodiscard]] std::optional<Held> held_for(const domain::ServiceIdentity& service) const;

    /// @brief Writes the version of a holding into the table unless the service now holds something else.
    /// @param service The service.
    /// @param seen The holding the answer was made on.
    void publish(const domain::ServiceIdentity& service, const Held& seen) const;

    /// @brief Drops a holding the storage no longer has, unless the service now holds something else.
    /// @param service The service.
    /// @param seen The holding that was found missing.
    /// @return True when the holding was dropped; false when the service holds another one now, or none.
    bool drop(const domain::ServiceIdentity& service, const Held& seen) const;

    /// @brief The holding was replaced while its image was read, so the question is asked again.
    struct Replaced {};

    /// @brief How the read of the image of one holding ended: with the logo, with a refusal, or with the holding replaced meanwhile.
    using HeldRead = std::variant<StoredLogo, LogoError, Replaced>;

    /// @brief Reads the image of a holding, and takes its version again when the image is not the one the holding was versioned from.
    /// @details The one place that takes the version of a logo read from its storage.
    /// @param service The service.
    /// @param seen The holding the question was made on.
    /// @return How the read ended.
    [[nodiscard]] HeldRead read_held(const domain::ServiceIdentity& service, Held seen) const;

    /// @brief Writes a warning unless the archive already wrote `warnings_per_minute` of them in the minute, and says how many it held back.
    /// @param site The constant that names where the line arose.
    /// @param format The message, in the format of `std::format`.
    /// @param arguments The values of the message.
    template <typename... Arguments>
    void warn(std::string_view site, std::format_string<Arguments...> format, Arguments&&... arguments) const
    {
        unsigned held_back = 0;
        {
            const std::scoped_lock lock(warning_mutex_);
            if (!warnings_.admit(clock_->now())) {
                ++held_back_;
                return;
            }
            held_back = std::exchange(held_back_, 0U);
        }
        if (held_back != 0) { diagnostics_->debug("logo.warnings_capped", "{} warnings of the archive were held back.", held_back); }
        diagnostics_->warning(site, format, std::forward<Arguments>(arguments)...);
    }

    std::unique_ptr<LogoStorage> storage_;
    std::shared_ptr<Diagnostics> diagnostics_;
    std::shared_ptr<const SteadyClock> clock_;
    /// @brief Guards the cap of warnings.
    mutable std::mutex warning_mutex_;
    mutable RateWindow warnings_{warnings_per_minute, std::chrono::minutes(1)};
    mutable unsigned held_back_ = 0;
    /// @brief Makes setting and removing take turns, so that the count of logos and the order of writes are exact.
    std::mutex writing_;
    /// @brief Guards the table of what is kept, and nothing the storage does.
    mutable std::mutex mutex_;
    mutable std::map<domain::ServiceIdentity, Held> held_;
    /// @brief The last generation given to a holding.
    mutable std::uint64_t generations_ = 0;
};

} // namespace qvn::application