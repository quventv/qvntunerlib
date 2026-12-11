#pragma once

#include "qvntuner/qvntuner.h"
#include "qvntuner/teletext.hpp"

namespace qvn::cabi {

/// @brief Hands the events of a teletext subscription to the function a caller of the C interface gave.
/// @details The function and its pointer are copied, so nothing of the caller's is needed after the subscription is made but the two.
class TeletextCallbackSink final : public qvntuner::TeletextSink {
public:
    /// @brief Keeps the function and the pointer of a caller.
    /// @param function Called for each event; not null.
    /// @param user Handed to the function.
    TeletextCallbackSink(qvn_teletext_function function, void* user) noexcept : function_(function), user_(user) {}

    /// @brief Maps the event to its record and calls the function.
    /// @param event The event, valid during the call only.
    void deliver(const qvntuner::TeletextEvent& event) noexcept override;

private:
    qvn_teletext_function function_;
    void* user_;
};

} // namespace qvn::cabi
