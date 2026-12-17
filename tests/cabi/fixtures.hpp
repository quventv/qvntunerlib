#pragma once

#include <cstdint>
#include <expected>
#include <memory>
#include <mutex>
#include <new>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "application/scan_job.hpp"
#include "application/tuned_channel_streams.hpp"
#include "cabi/catalog_source.hpp"
#include "cabi/handles.hpp"
#include "fake_backend.hpp"
#include "host/session_opener.hpp"
#include "qvntuner/qvntuner.h"
#include "session/session_access.hpp"

namespace qvn::cabi::testing {

/// @brief Opens sessions over a catalogue of fake backends, as the host does over the backends of a build.
class OpenerSource final : public CatalogSource {
public:
    /// @brief Makes the source over the fake backends of a state.
    /// @param state What the fake backend shares with the case.
    explicit OpenerSource(const std::shared_ptr<qvn::testing::FakeBackendState>& state)
    {
        catalogue_.add("fake", [state](const application::BackendRequest&) { return std::make_unique<qvn::testing::FakeBackend>(1, state); });
        catalogue_.add("empty", [state](const application::BackendRequest&) { return std::make_unique<qvn::testing::FakeBackend>(0, state); });
    }

    /// @brief Makes the source over a catalogue of the case.
    /// @param catalogue The backends the source holds.
    explicit OpenerSource(session::BackendCatalogue catalogue) : catalogue_(std::move(catalogue)) {}

    /// @brief Lists the names of the fake backends.
    /// @return The names, in alphabetical order.
    [[nodiscard]] std::vector<std::string> names() const override { return catalogue_.names(); }

    /// @brief Tells whether a name is a fake backend.
    /// @param name The name.
    /// @return True when it is.
    [[nodiscard]] bool holds(std::string_view name) const override { return catalogue_.holds(name); }

    /// @brief Opens a session over a fake backend.
    /// @param options What the session is made from.
    /// @return The session, or the reason it was not opened.
    [[nodiscard]] std::expected<qvntuner::Session, qvntuner::Error> open(const qvntuner::Options& options) const override
    {
        return host::SessionOpener(catalogue_, nullptr).open(options);
    }

private:
    session::BackendCatalogue catalogue_;
};

/// @brief Refuses every call in one of the ways a function of the library may fail.
class ThrowingSource final : public CatalogSource {
public:
    /// @brief The ways to fail.
    enum class Way {
        /// @brief Throws `std::bad_alloc`.
        memory,
        /// @brief Throws `std::runtime_error`.
        runtime,
        /// @brief Throws a value that is not an exception.
        foreign,
    };

    /// @brief Makes the source.
    /// @param way How every call fails.
    explicit ThrowingSource(Way way) noexcept : way_(way) {}

    /// @brief Fails.
    /// @return Nothing.
    [[nodiscard]] std::vector<std::string> names() const override { fail(); }

    /// @brief Fails.
    /// @return Nothing.
    [[nodiscard]] bool holds(std::string_view) const override { fail(); }

    /// @brief Fails.
    /// @return Nothing.
    [[nodiscard]] std::expected<qvntuner::Session, qvntuner::Error> open(const qvntuner::Options&) const override { fail(); }

private:
    /// @brief Throws as the way says.
    [[noreturn]] void fail() const;

    /// @brief How every call fails.
    Way way_;
};

inline void ThrowingSource::fail() const
{
    switch (way_) {
    case Way::memory: throw std::bad_alloc();
    case Way::runtime: throw std::runtime_error("fixture fault");
    case Way::foreign: throw 42;
    }
    std::unreachable();
}

/// @brief Keeps the lines a session writes through the C function of a caller.
struct LineKeeper {
    /// @brief One line with its level.
    struct Line {
        /// @brief The `QVN_LOG_*` value.
        std::uint32_t level;
        /// @brief The text.
        std::string text;
        /// @brief The length the library gave.
        std::uint64_t length;
    };

    /// @brief The function the library calls.
    /// @param user A `LineKeeper`.
    /// @param level The level.
    /// @param message The text.
    /// @param length The length of the text.
    static void keep(void* user, std::uint32_t level, const char* message, std::uint64_t length)
    {
        auto& keeper = *static_cast<LineKeeper*>(user);
        const std::scoped_lock lock(keeper.mutex);
        keeper.lines.push_back({level, std::string(message), length});
    }

    /// @brief Tells whether a line holds a text.
    /// @param text The text.
    /// @return True when one does.
    [[nodiscard]] bool holds(std::string_view text)
    {
        const std::scoped_lock lock(mutex);
        for (const auto& line : lines) { if (line.text.contains(text)) { return true; } }
        return false;
    }

    /// @brief Guards the lines.
    std::mutex mutex;
    /// @brief The lines, in the order they came.
    std::vector<Line> lines;
};

/// @brief Destroys a session handle when the case ends.
using SessionHandle = std::unique_ptr<qvn_session, decltype(&qvn_session_destroy)>;

/// @brief Wraps a session in a handle the case owns.
/// @param session The session.
/// @param log The relay of the log, or null.
/// @return The handle.
inline SessionHandle handle_of(qvntuner::Session session, std::shared_ptr<qvntuner::LogSink> log = {})
{
    return SessionHandle(new qvn_session{std::move(session), std::move(log)}, &qvn_session_destroy);
}

/// @brief Opens a session over a fake backend with a restored line-up, and wraps it.
/// @param state What the fake backend shares with the case.
/// @param restored The channels the persistence restores.
/// @return The handle.
inline SessionHandle open_handle(const std::shared_ptr<qvn::testing::FakeBackendState>& state, std::vector<application::Channel> restored = {})
{
    return handle_of(qvn::testing::session_from(qvn::testing::dependencies_for(state, std::move(restored))));
}

/// @brief Makes a channel the persistence restores.
/// @param number The number of the channel.
/// @param service The identifier of the service.
/// @param hertz The frequency of its carrier.
/// @return The channel.
inline application::Channel restored_channel(std::uint32_t number, std::uint16_t service, std::uint64_t hertz)
{
    return application::Channel{application::NumberedService{application::ScannedService{1, 1, domain::ServiceId(service), std::nullopt, "Rete"}, number},
        std::make_shared<domain::TerrestrialMultiplex>(*domain::Frequency::from_hertz(hertz), 8'000'000, std::nullopt)};
}

/// @brief Makes the three channels the cases restore.
/// @return The channels, numbered 12, 3 and 40.
inline std::vector<application::Channel> three_channels()
{
    return {restored_channel(12, 2, 546'000'000), restored_channel(3, 1, 546'000'000), restored_channel(40, 3, 682'000'000)};
}

} // namespace qvn::cabi::testing