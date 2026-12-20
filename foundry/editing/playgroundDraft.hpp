/// @file
/// @brief What the Generate Playground dialog has chosen, and what would come of it, before any level is
/// replaced.
/// @details The zones are laid out by prkos/procgen/playground and made a level by
/// prkos/level/playgroundLevel.hpp; the rulers, the grid and its snapping have no part in it. The preview is
/// the layout alone, without rock: a fraction of a millisecond, and only when a choice or the profile has
/// changed.
/// @code
///   foundry::PlaygroundDraft draft;
///   draft.options.zones = {prkos::playground::Zone::TwoBuildings};
///   if (draft.preview(profile.get()).problem.empty()) {
///       session.replace(draft.level(*profile.get()), false);   // a new level, not saved yet
///   }
/// @endcode
#pragma once
#include "prkos/level/levelDocument.hpp"
#include "prkos/procgen/playground/playground.hpp"

#include <optional>
#include <string>
#include <vector>

namespace foundry {

/// @brief What a choice would give.
struct PlaygroundPreview {
    std::string problem; ///< Why it gives no level; empty when it does.
    std::size_t tests = 0;
    double lengthM = 0;
    std::vector<std::string> notes; ///< What the profile leaves out, and why.
};

class PlaygroundDraft {
public:
    /// The dialog's choice; every zone to begin with.
    prkos::playground::Options options = everyZone();

    /// @param her The profile in force, or null without one.
    /// @return What the choice gives now. Borrowed until the next call.
    const PlaygroundPreview& preview(const prkos::profile::MovementProfile* her);
    /// @return The new level.
    /// @throws std::invalid_argument for a choice whose preview has a problem.
    prkos::LevelDocument level(const prkos::profile::MovementProfile& her) const;

private:
    static prkos::playground::Options everyZone();

    PlaygroundPreview preview_;
    /// What `preview_` was made of.
    std::optional<prkos::playground::Options> made_;
    std::optional<prkos::profile::MovementProfile> for_;
};

} // namespace foundry
