#pragma once

#include <functional>

#include "tsDuckContext.h"
#include "tsTunerBase.h"

namespace qvn::adapters {

/// @brief Lists the tuners of the machine and closes each one when the list is destroyed.
/// @details `ts::TunerBase::GetAllTuners` returns every tuner open, and a tuner closes none of its descriptors when it is destroyed:
/// a list left to go out of scope keeps one frontend open for each tuner it held, and the kernel does not finish the removal of a
/// device while one is open.
class ListedTuners final {
public:
    /// @brief Fills a vector with the open tuners of the machine.
    /// @details The signature of `ts::TunerBase::GetAllTuners`: it returns `false` when a tuner could not be opened and still fills the vector with the ones that were.
    using Lister = std::function<bool(ts::DuckContext&, ts::TunerPtrVector&)>;

    /// @brief Lists the tuners of the machine.
    /// @param duck The decoder context; it outlives the list.
    explicit ListedTuners(ts::DuckContext& duck) : ListedTuners(duck, &ts::TunerBase::GetAllTuners) {}

    /// @brief Lists the tuners a function finds.
    /// @param duck The decoder context; it outlives the list.
    /// @param lister The function; what it throws is thrown again once the tuners it had opened are closed.
    ListedTuners(ts::DuckContext& duck, const Lister& lister)
    {
        try {
            complete_ = lister(duck, tuners_);
        } catch (...) {
            close();
            throw;
        }
    }

    ListedTuners(const ListedTuners&) = delete;
    ListedTuners& operator=(const ListedTuners&) = delete;

    /// @brief Closes every tuner of the list.
    ~ListedTuners() { close(); }

    /// @brief Tells whether every tuner of the machine was opened.
    /// @return `false` when one could not be, a removed device among them; `tuners` holds the others.
    [[nodiscard]] bool complete() const noexcept { return complete_; }

    /// @brief Gets the tuners that were opened.
    /// @return The tuners, which stay open until the list is destroyed.
    [[nodiscard]] const ts::TunerPtrVector& tuners() const noexcept { return tuners_; }

private:
    /// @brief Closes every tuner of the list, once each.
    void close() noexcept
    {
        for (const auto& tuner : tuners_) {
            if (tuner) { static_cast<void>(tuner->close(true)); }
        }
    }

    ts::TunerPtrVector tuners_;
    bool complete_ = false;
};

} // namespace qvn::adapters
