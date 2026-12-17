#pragma once

#include <cstddef>
#include <cstdint>
#include <mutex>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

namespace qvn::application {

/// @brief Names the unit a tuner states a measure in.
enum class SignalUnit {
    /// @brief A number whose meaning is the driver's own.
    counter,
    /// @brief A share from 0 to 100.
    percent,
    /// @brief Thousandths of a decibel.
    millidecibel,
};

/// @brief Gets the stable code of a unit.
/// @param unit The unit.
/// @return The code.
[[nodiscard]] constexpr std::string_view code_of(SignalUnit unit) noexcept
{
    switch (unit) {
    case SignalUnit::counter:
        return "counter";
    case SignalUnit::percent:
        return "percent";
    case SignalUnit::millidecibel:
        return "millidecibel";
    }
    return "unknown";
}

/// @brief Describes an explicitly known counter scale.
enum class SignalScale {
    /// @brief The driver's counter has no portable calibration.
    unspecified,
    /// @brief The SES1 signal level range from 0 to 255.
    ses1_level,
    /// @brief The SES1 quality range from 0 to 15.
    ses1_quality,
};

/// @brief Holds one measure of a tuner.
struct SignalMeasure {
    /// @brief The largest value of a measure in percent.
    static constexpr long long maximum_percent = 100;

    /// @brief The value.
    long long value;
    /// @brief Its unit.
    SignalUnit unit;
    /// @brief The known scale of a counter, when available.
    SignalScale scale = SignalScale::unspecified;

    /// @brief Tells whether the value lies in the range its unit allows.
    /// @return `false` for a percent outside 0 to `maximum_percent`; `true` for every other unit.
    [[nodiscard]] constexpr bool in_range() const noexcept
    {
        return unit != SignalUnit::percent || (value >= 0 && value <= maximum_percent);
    }
};

/// @brief Describes what a tuner receives at one moment.
struct SignalReading {
    /// @brief Whether the tuner is locked to its carrier.
    bool locked = false;
    /// @brief The strength, when the driver states it.
    std::optional<SignalMeasure> strength;
    /// @brief The signal to noise ratio, when the driver states it.
    std::optional<SignalMeasure> noise_ratio;
    /// @brief The driver-reported fraction of successfully extracted data, when available.
    std::optional<SignalMeasure> quality{};
    /// @brief Whether a signal probe holds the tuner, which the board does not know and a decorator of the readings sets.
    bool probe = false;
};

/// @brief Reads the signal state of a set of tuners without changing it.
class SignalReadings {
public:
    virtual ~SignalReadings() = default;
    /// @brief Gets the number of tuners.
    /// @return The count.
    [[nodiscard]] virtual std::size_t tuners() const noexcept = 0;

    /// @brief Gets the last reading for a tuner.
    /// @param tuner The zero-based index.
    /// @return The reading, or none when unavailable or out of range.
    [[nodiscard]] virtual std::optional<SignalReading> read(std::size_t tuner) const = 0;

protected:
    SignalReadings() = default;
};

/// @brief Keeps the last reading of each tuner that is open, for any number of threads.
class SignalBoard final : public SignalReadings {
public:
    /// @brief Owns a scan's generation-scoped publication until closed.
    /// @details The board outlives its publication.
    class ScanPublication final {
    public:
        ScanPublication(const ScanPublication&) = delete;
        ScanPublication& operator=(const ScanPublication&) = delete;

        /// @brief Takes the slot of another publication, which is left closed.
        /// @param other The publication to take it from.
        ScanPublication(ScanPublication&& other) noexcept
            : owner_(std::exchange(other.owner_, nullptr)), tuner_(other.tuner_), generation_(other.generation_) {}

        /// @brief Closes this publication and takes the slot of another.
        /// @param other The publication to take it from.
        /// @return This publication.
        ScanPublication& operator=(ScanPublication&& other) noexcept
        {
            if (this != &other) {
                close();
                owner_ = std::exchange(other.owner_, nullptr);
                tuner_ = other.tuner_;
                generation_ = other.generation_;
            }
            return *this;
        }
        /// @brief Releases the slot if this generation still owns it.
        ~ScanPublication() { close(); }

        /// @brief Publishes a measurement only while this generation still owns the slot.
        /// @param reading The current tuner measurement.
        void publish(const SignalReading& reading) noexcept
        {
            if (owner_) { owner_->publish_scan(tuner_, generation_, reading); }
        }

        /// @brief Releases the slot if this generation still owns it.
        void close() noexcept
        {
            if (auto* owner = std::exchange(owner_, nullptr)) { owner->clear_scan(tuner_, generation_); }
        }

    private:
        friend class SignalBoard;

        /// @brief Makes the publication of a generation.
        /// @param owner The board, or null for a publication that was refused.
        /// @param tuner The zero-based index of the tuner.
        /// @param generation The scan generation.
        ScanPublication(SignalBoard* owner, std::size_t tuner, std::uint64_t generation) noexcept
            : owner_(owner), tuner_(tuner), generation_(generation) {}

        /// @brief The board; null once closed or when the publication was refused.
        SignalBoard* owner_;
        /// @brief The tuner the publication writes to.
        std::size_t tuner_;
        /// @brief The generation that owns the slot.
        std::uint64_t generation_;
    };

    /// @brief Initializes a board of tuners with no reading.
    /// @param tuners The number of tuners.
    explicit SignalBoard(std::size_t tuners) : readings_(tuners) {}

    /// @brief Gets the number of tuners.
    /// @return The number of tuners.
    [[nodiscard]] std::size_t tuners() const noexcept override { return readings_.size(); }

    /// @brief Keeps a reception reading and supersedes any scan publication.
    /// @param tuner The zero-based index of the tuner; an index past the last is ignored.
    /// @param reading The reading.
    void publish(std::size_t tuner, const SignalReading& reading)
    {
        const std::scoped_lock lock(mutex_);
        if (tuner < readings_.size()) {
            readings_[tuner].scan_generation.reset();
            readings_[tuner].reading = reading;
        }
    }

    /// @brief Forgets the reading of a tuner that was closed.
    /// @param tuner The zero-based index of the tuner; an index past the last is ignored.
    void clear(std::size_t tuner)
    {
        const std::scoped_lock lock(mutex_);
        if (tuner < readings_.size()) {
            readings_[tuner].scan_generation.reset();
            readings_[tuner].reading.reset();
        }
    }

    /// @brief Gets the last reading of a tuner.
    /// @param tuner The zero-based index of the tuner.
    /// @return The reading; nothing when the tuner is closed or the index is past the last.
    [[nodiscard]] std::optional<SignalReading> read(std::size_t tuner) const override
    {
        const std::scoped_lock lock(mutex_);
        return tuner < readings_.size() ? readings_[tuner].reading : std::nullopt;
    }

    /// @brief Opens the signal slot for a newly accepted scan generation.
    /// @param tuner The zero-based tuner index.
    /// @param generation The nonzero accepted scan generation.
    /// @return A publication that cannot overwrite a newer scan or reception.
    [[nodiscard]] ScanPublication begin_scan(std::size_t tuner, std::uint64_t generation)
    {
        const std::scoped_lock lock(mutex_);
        if (tuner >= readings_.size() || generation == 0 || generation <= readings_[tuner].last_scan_generation) {
            return ScanPublication(nullptr, tuner, generation);
        }
        auto& slot = readings_[tuner];
        slot.last_scan_generation = generation;
        slot.scan_generation = generation;
        slot.reading = SignalReading{};
        return ScanPublication(this, tuner, generation);
    }

private:
    /// @brief What the board keeps for one tuner.
    struct Slot {
        /// @brief The last reading, or nothing while the tuner is closed.
        std::optional<SignalReading> reading;
        /// @brief The generation of the scan that publishes to the slot, or nothing when a reception or no scan does.
        std::optional<std::uint64_t> scan_generation;
        /// @brief The newest generation a scan was opened with; an older or equal one is refused.
        std::uint64_t last_scan_generation = 0;
    };

    /// @brief Keeps a scan reading while its generation still owns the slot.
    /// @param tuner The zero-based index of the tuner.
    /// @param generation The generation of the publication.
    /// @param reading The reading.
    void publish_scan(std::size_t tuner, std::uint64_t generation, const SignalReading& reading) noexcept
    {
        const std::scoped_lock lock(mutex_);
        if (tuner < readings_.size() && readings_[tuner].scan_generation == generation) {
            readings_[tuner].reading = reading;
        }
    }

    /// @brief Forgets the reading of a scan while its generation still owns the slot.
    /// @param tuner The zero-based index of the tuner.
    /// @param generation The generation of the publication.
    void clear_scan(std::size_t tuner, std::uint64_t generation) noexcept
    {
        const std::scoped_lock lock(mutex_);
        if (tuner < readings_.size() && readings_[tuner].scan_generation == generation) {
            readings_[tuner].scan_generation.reset();
            readings_[tuner].reading.reset();
        }
    }

    /// @brief Guards the slots.
    mutable std::mutex mutex_;
    /// @brief The slot of each tuner.
    std::vector<Slot> readings_;
};

} // namespace qvn::application
