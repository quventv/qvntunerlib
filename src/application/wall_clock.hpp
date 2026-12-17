#pragma once

#include <chrono>
#include <concepts>
#include <functional>
#include <type_traits>
#include <utility>

namespace qvn::application {

/// @brief Gives the present instant in universal time, to the second.
/// @details A component that tells which events have ended, or when a record expires, asks this port and not the system, so
/// a test can move the instant at will. The monotonic clocks that measure waits stay as they are.
class WallClock {
public:
    /// @brief Destroys the port.
    virtual ~WallClock() = default;

    /// @brief Gets the present instant.
    /// @return The instant, in universal time.
    [[nodiscard]] virtual std::chrono::sys_seconds now() const = 0;

protected:
    /// @brief Makes the base of a clock.
    WallClock() = default;
    /// @brief Copies the base of a clock.
    WallClock(const WallClock&) = default;
    /// @brief Assigns the base of a clock.
    WallClock& operator=(const WallClock&) = default;
};

/// @brief Reads the clock of the system.
class SystemWallClock final : public WallClock {
public:
    /// @inheritdoc
    [[nodiscard]] std::chrono::sys_seconds now() const override
    {
        return std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now());
    }
};

/// @brief Names what a callable must give to stand for the clock.
/// @tparam Source The callable.
template <typename Source>
concept InstantSource = std::regular_invocable<const Source&> && std::convertible_to<std::invoke_result_t<const Source&>, std::chrono::sys_seconds>;

/// @brief Answers with what a callable gives, so a caller can state an instant without a class of its own.
/// @tparam Source The callable, held by value and called without arguments.
template <InstantSource Source>
class CallableWallClock final : public WallClock {
public:
    /// @brief Makes a clock.
    /// @param source The callable that gives the instant.
    explicit CallableWallClock(Source source) noexcept(std::is_nothrow_move_constructible_v<Source>) : source_(std::move(source)) {}

    /// @inheritdoc
    [[nodiscard]] std::chrono::sys_seconds now() const override { return std::invoke(source_); }

private:
    /// @brief Gives the instant.
    Source source_;
};

} // namespace qvn::application
