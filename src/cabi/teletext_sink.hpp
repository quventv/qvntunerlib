#pragma once

#include <memory>
#include <utility>

#include "qvntuner/qvntuner.h"
#include "qvntuner/session.hpp"
#include "qvntuner/teletext.hpp"

namespace qvn::cabi {

/// @brief Hands the events of a teletext subscription to the function a caller of the C interface gave.
/// @details The function and its pointer are copied, so nothing of the caller's is needed after the subscription is made but the two.
class TeletextCallbackSink final : public qvntuner::TeletextSink {
public:
    /// @brief Keeps the function and the pointer of a caller.
    /// @param function Called for each event; not null.
    /// @param user Handed to the function.
    /// @param log Told of a cue that could not be made; null when the caller gave no log function.
    TeletextCallbackSink(qvn_teletext_function function, void* user, std::shared_ptr<qvntuner::LogSink> log = {}) noexcept
        : function_(function), user_(user), log_(std::move(log))
    {
    }

    /// @brief Maps the event to its record and calls the function.
    /// @param event The event, valid during the call only.
    void deliver(const qvntuner::TeletextEvent& event) noexcept override;

private:
    /// @brief The function of the caller.
    qvn_teletext_function function_;
    /// @brief The pointer handed to the function.
    void* user_;
    /// @brief Told of a cue that could not be made, or null.
    std::shared_ptr<qvntuner::LogSink> log_;
};

} // namespace qvn::cabi
