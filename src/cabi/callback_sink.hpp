#pragma once

#include "qvntuner/events.hpp"
#include "qvntuner/qvntuner.h"

namespace qvn::cabi {

/// @brief Hands the events of a subscription to the functions a caller of the C interface gave.
/// @details The functions are copied, so the structure of the caller may go. A function that is null asks for no event of its kind;
/// `on_lagged` and `on_ended` are called whatever the others are, when they are set.
class CallbackSink final : public qvntuner::EventSink {
public:
    /// @brief Copies the functions of a caller.
    /// @param given The caller's structure, at least the size of the first version; only the bytes its `struct_size` covers are read.
    explicit CallbackSink(const qvn_event_callbacks& given) noexcept;

    /// @brief Calls the function that stands for the kind of the event, when one was given.
    /// @param event The event, valid during the call only.
    void deliver(const qvntuner::Event& event) noexcept override;

    /// @brief Tells the kinds of event the functions ask for.
    /// @return The kinds whose function is not null; none when the caller gave only `on_lagged` or `on_ended`, or nothing.
    [[nodiscard]] qvntuner::EventKinds kinds() const noexcept;

private:
    /// @brief The functions of the caller, copied.
    qvn_event_callbacks callbacks_{};
};

} // namespace qvn::cabi