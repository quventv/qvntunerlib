#pragma once

#include <memory>
#include <utility>

#include <spdlog/logger.h>

#include "adapters/tsduck/tsduck_decoding.hpp"

namespace qvn::testing {

/// @brief Gives the TSDuck bridge a logger for the scope of a test and takes it away afterwards.
class BridgeLogScope final {
public:
    /// @brief Gives the bridge the logger.
    /// @param log The logger; it must outlive the scope.
    explicit BridgeLogScope(std::shared_ptr<spdlog::logger> log)
    {
        static_cast<void>(adapters::TsduckDecoding::open({}, std::move(log)));
    }

    /// @brief Leaves the bridge with no logger.
    ~BridgeLogScope() { static_cast<void>(adapters::TsduckDecoding::open()); }

    /// @brief Deleted.
    /// @param other The scope.
    BridgeLogScope(const BridgeLogScope& other) = delete;
    /// @brief Deleted.
    /// @param other The scope.
    /// @return This scope.
    BridgeLogScope& operator=(const BridgeLogScope& other) = delete;
};

} // namespace qvn::testing
