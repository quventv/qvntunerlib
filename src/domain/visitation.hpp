#pragma once

#include <concepts>
#include <optional>
#include <stdexcept>
#include <utility>

namespace qvn::domain {

/// @brief Lists the kinds of a closed family, once, for its visitor and its elements.
/// @tparam Each The kinds.
template <typename... Each>
struct KindList {};

/// @brief Answers for one kind.
/// @tparam Result The type of the answer.
/// @tparam Kind The kind.
template <std::movable Result, typename Kind>
class KindVisitor {
public:
    virtual ~KindVisitor() = default;

    /// @brief Answers for an element of the kind.
    /// @param element The element.
    /// @return The answer.
    virtual Result visit(const Kind& element) = 0;
};

/// @brief Answers one question about an element of a family, once per kind.
/// @tparam Result The type of the answer.
/// @tparam List The kinds of the family, as a `KindList`.
template <std::movable Result, typename List>
class Visitor;

/// @brief Answers one question about an element of a family, once per kind.
/// @details A visitor overrides `visit` for every kind of the list; one it leaves out stops the build where the visitor is made.
/// @tparam Result The type of the answer: a value, never `void` or a reference.
/// @tparam Kinds The kinds of the family.
template <std::movable Result, typename... Kinds>
class Visitor<Result, KindList<Kinds...>> : public KindVisitor<Result, Kinds>... {
public:
    using KindVisitor<Result, Kinds>::visit...;
};

/// @brief Takes an element of one kind through a virtual call whose answer type it does not know.
/// @tparam Kind The kind.
template <typename Kind>
class KindTarget {
public:
    virtual ~KindTarget() = default;

    /// @brief Takes the element.
    /// @param element The element.
    virtual void on(const Kind& element) const = 0;
};

/// @brief Is an element of a closed family.
/// @tparam List The kinds of the family, as a `KindList`.
template <typename List>
class Visitable;

/// @brief Is an element of a closed family, which hands itself to the member of a visitor for its own kind.
/// @details Each kind overrides `dispatch_to` with `dispatch.on(*this)`.
/// @tparam Kinds The kinds of the family.
template <typename... Kinds>
class Visitable<KindList<Kinds...>> {
public:
    virtual ~Visitable() = default;

    /// @brief Hands the element to the visitor's member for its kind.
    /// @tparam Result The type of the answer.
    /// @param visitor The visitor.
    /// @return The visitor's answer.
    /// @exception std::logic_error An implementation of the family did not dispatch.
    template <std::movable Result>
    [[nodiscard]] Result accept(Visitor<Result, KindList<Kinds...>>& visitor) const
    {
        const Answering<Result, Kinds...> dispatch{visitor};
        dispatch_to(dispatch);
        if (!dispatch.result) { throw std::logic_error("A visitor was not dispatched"); }
        return std::move(*dispatch.result);
    }

protected:
    /// @brief Carries a typed visitor through the untyped virtual call.
    struct DispatchBase : KindTarget<Kinds>... {
        using KindTarget<Kinds>::on...;
    };

    Visitable() = default;
    Visitable(const Visitable&) = default;
    Visitable& operator=(const Visitable&) = default;

    /// @brief Calls the dispatch member for the element's own kind.
    /// @param dispatch The dispatch to call.
    virtual void dispatch_to(const DispatchBase& dispatch) const = 0;

private:
    /// @brief Carries a visitor through the call of one kind after another.
    /// @tparam Result The type of the answer.
    /// @tparam Remaining The kinds still to answer for.
    template <typename Result, typename... Remaining>
    struct Answering;

    /// @brief Holds the visitor and its answer.
    template <typename Result>
    struct Answering<Result> : DispatchBase {
        /// @brief Holds a visitor.
        /// @param target The visitor.
        explicit Answering(Visitor<Result, KindList<Kinds...>>& target) noexcept : visitor(target) {}

        /// @brief The visitor.
        Visitor<Result, KindList<Kinds...>>& visitor;
        /// @brief The answer, once a kind was dispatched.
        mutable std::optional<Result> result;
    };

    /// @brief Answers for one more kind, over the ones answered below it.
    template <typename Result, typename Kind, typename... Rest>
    struct Answering<Result, Kind, Rest...> : Answering<Result, Rest...> {
        using Answering<Result, Rest...>::Answering;
        using Answering<Result, Rest...>::on;

        /// @inheritdoc
        void on(const Kind& element) const override { this->result.emplace(this->visitor.visit(element)); }
    };
};

} // namespace qvn::domain
