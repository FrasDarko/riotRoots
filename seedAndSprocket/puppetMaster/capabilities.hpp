/// @file
/// @brief What a character can do as its controller says, without an experiment: for the game, at any time.
/// @details Read off the tuning in force and the questions the controllers answer themselves. What they do
/// not know is left out, and a plan that needs it is not made. A character that cannot jump still walks: the
/// Crawler has no jump at all, and holds to walls and ceilings instead.
///
/// @code
///   const Capabilities machine = capabilitiesOf(session.tuning(), play::CharacterKind::Crawler);
///   if (gapM > 0 && !machine.jumpHeightM) { /* it goes round, or waits */ }
/// @endcode
#pragma once
#include "play/session.hpp"

#include <optional>

namespace seedAndSprocket::puppetMaster {

/// @brief A character's size and abilities, metres and metres a second.
struct Capabilities {
    double heightM = 0; ///< Standing, over the ground: the room it needs.
    double widthM = 0;
    double speed = 0;                        ///< Its fastest along level ground.
    double slowSpeed = 0;                    ///< With walk held.
    std::optional<double> jumpHeightM;       ///< With the button held.
    std::optional<double> secondJumpHeightM; ///< What a second jump in the air adds at most.
    bool wallJump = false;
    double clingDeg = 0; ///< It stands on surfaces up to this steep; 180: on ceilings too.
};

Capabilities capabilitiesOf(const play::SessionTuning& tuning, play::CharacterKind kind);

} // namespace seedAndSprocket::puppetMaster
