#pragma once

#include <chrono>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <utility>
#include <vector>

#include "eventually.hpp"
#include "fake_backend.hpp"
#include "qvntuner/session.hpp"

namespace qvn::testing {

/// @brief Scans a session over a fake backend again and again, each scan leaving a line-up the one before did not have.
/// @details A watcher that reads a session compares each reading with the one before, so an event is told only when something
/// changed after the first reading. A case that cannot know when that reading was made scans until what it waits for is heard.
class ScanRounds final {
public:
    /// @brief Makes the backend lock to the one carrier of the default plan table.
    /// @param state What the fake backend shares with the case.
    explicit ScanRounds(std::shared_ptr<FakeBackendState> state) : state_(std::move(state))
    {
        const std::scoped_lock lock(state_->mutex);
        state_->lockable = {546'000'000};
    }

    /// @brief Gives the next scan one service more than the one before.
    void arrange()
    {
        ++round_;
        std::vector<application::ScannedService> services;
        for (std::uint16_t each = 0; each < round_; ++each) {
            services.push_back(application::ScannedService{1, 1, domain::ServiceId(static_cast<std::uint16_t>(0x10 + each)), std::nullopt, "Prova"});
        }
        const std::scoped_lock lock(state_->mutex);
        state_->services = std::move(services);
    }

    /// @brief Tells whether the last scan that was arranged has ended.
    /// @param session The session.
    /// @return True when no scan runs and as many scans as were arranged have begun.
    [[nodiscard]] bool finished(const qvntuner::Session& session) const
    {
        const auto status = session.scan_status();
        return !status.running && status.generation >= round_;
    }

    /// @brief Scans until a condition holds, for as long as the guard allows.
    /// @tparam Start Starts a scan by whatever surface the case tests.
    /// @tparam Heard Tells whether what the case waits for was heard.
    /// @param session The session.
    /// @param start Starts a scan.
    /// @param heard The condition.
    /// @param guard The longest the case waits, spent only when it fails.
    /// @return True when the condition held within the guard.
    template <class Start, class Heard>
    [[nodiscard]] bool until_heard(const qvntuner::Session& session, Start start, Heard heard, std::chrono::milliseconds guard = std::chrono::seconds(10))
    {
        const auto deadline = std::chrono::steady_clock::now() + guard;
        while (std::chrono::steady_clock::now() < deadline) {
            arrange();
            start();
            if (!eventually([&] { return finished(session); })) { return false; }
            if (eventually(heard, std::chrono::seconds(1))) { return true; }
        }
        return false;
    }

private:
    /// @brief What the fake backend shares with the case.
    std::shared_ptr<FakeBackendState> state_;
    /// @brief How many scans were arranged.
    unsigned round_ = 0;
};

} // namespace qvn::testing