#pragma once

#include "application/lineup.hpp"
#include "application/lineup_persistence.hpp"

namespace qvn::session {

/// @brief Puts the channels of the snapshot into the line-up when it is made, so that what is built after it sees them.
/// @details A member declared after the line-up and before whatever reads the snapshot (the scan job reads the generation it
/// holds) restores in the order the members are made, which a call in the body of a constructor cannot.
class LineupRestore final {
public:
    /// @brief Loads the snapshot and gives its channels to the line-up as restored.
    /// @param lineup The line-up.
    /// @param persistence The snapshot; it also holds the generation once it has loaded.
    LineupRestore(application::Lineup& lineup, application::LineupPersistence& persistence) { lineup.replace_restored(persistence.load()); }
};

} // namespace qvn::session