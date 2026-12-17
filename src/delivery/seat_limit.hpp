#pragma once

#include <atomic>
#include <cstddef>
#include <optional>
#include <utility>

namespace qvn::delivery {

/// @brief Limits how many requests of one kind hold a worker of the frontend at once.
/// @details A request takes a seat before it blocks and gives it back when it ends, however it ends. The limit must outlive
/// every seat taken from it.
class SeatLimit final {
public:
    /// @brief Counts one request in a seat; the seat is given back when the object is destroyed.
    class Seat final {
    public:
        /// @brief Takes the seat of another object, which no longer holds one.
        /// @param other The seat to take.
        Seat(Seat&& other) noexcept : limit_(std::exchange(other.limit_, nullptr)) {}

        Seat(const Seat&) = delete;
        Seat& operator=(const Seat&) = delete;
        Seat& operator=(Seat&&) = delete;

        /// @brief Gives the seat back.
        ~Seat()
        {
            if (limit_ != nullptr) { limit_->taken_.fetch_sub(1); }
        }

    private:
        friend class SeatLimit;

        /// @brief Holds a seat of a limit.
        /// @param limit The limit, whose count was already raised.
        explicit Seat(SeatLimit& limit) noexcept : limit_(&limit) {}

        /// @brief The limit the seat is given back to; null once the seat was moved.
        SeatLimit* limit_;
    };

    /// @brief Makes a limit.
    /// @param seats How many requests may hold a seat at once.
    explicit SeatLimit(std::size_t seats) noexcept : seats_(seats) {}

    SeatLimit(const SeatLimit&) = delete;
    SeatLimit& operator=(const SeatLimit&) = delete;

    /// @brief Takes a seat.
    /// @return The seat, or nothing when all are taken.
    [[nodiscard]] std::optional<Seat> take() noexcept
    {
        auto current = taken_.load();
        do {
            if (current >= seats_) { return std::nullopt; }
        } while (!taken_.compare_exchange_weak(current, current + 1));
        return Seat(*this);
    }

    /// @brief Gets how many seats are taken.
    /// @return The count.
    [[nodiscard]] std::size_t taken() const noexcept { return taken_.load(); }

private:
    /// @brief How many seats there are.
    std::size_t seats_;
    /// @brief How many are taken.
    std::atomic<std::size_t> taken_{0};
};

} // namespace qvn::delivery