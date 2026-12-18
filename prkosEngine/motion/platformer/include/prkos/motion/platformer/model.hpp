/// @file
/// @brief Everything that shapes a character's movement, in one value a tuning tool edits.
/// @details The body's parameters, both speed curves, both jump curves and the climb's rhythm. A tool
/// changes `params` directly and replaces a curve object when one of its profiles changes; the game
/// builds a model once per kind of character and passes it to every step.
///
/// @code
///   prkos::platformer::Model model;                                   // the tuned defaults
///   model.params.gravity = 60 * prkos::platformer::unitsPerMetre;
///   auto profiles = model.jumpCurves.profiles();
///   profiles.jump.heightStatures = 1.5;
///   model.jumpCurves = prkos::platformer::JumpCurves(profiles);       // rebuilt: its tables follow
///   auto summary = prkos::platformer::jumpSummary(model);             // what the numbers add up to
/// @endcode
#pragma once
#include "prkos/motion/platformer/climbRhythm.hpp"
#include "prkos/motion/platformer/jumpCurve.hpp"
#include "prkos/motion/platformer/params.hpp"
#include "prkos/motion/platformer/speedCurve.hpp"

namespace prkos::platformer {

/// @brief The movement of one kind of character. About 50 KiB (the curves' tables): keep it, do not
/// copy it per frame.
struct Model {
    Params params;
    SpeedCurves speedCurves;
    JumpCurves jumpCurves;
    ClimbRhythm climbRhythm;
};

/// @brief What the jump curves and the parameters add up to, as a tuning tool reports it.
struct JumpSummary {
    double tapApexMetres;    ///< The jump's height with the key let go at once.
    double heldApexMetres;   ///< The jump's height with the key held.
    double doubleApexMetres; ///< What a held double jump adds.
    /// Landing a held jump on level ground feels like a real drop of this height, m: the height with
    /// the same landing speed under real gravity scaled by the body's.
    double landingDropMetres;
    /// The same for a double jump made at the jump's apex.
    double doubleLandingDropMetres;
    bool landingRolls;       ///< `landingDropMetres` reaches `Params::rollFromDropMetres`.
    bool doubleLandingRolls; ///< `doubleLandingDropMetres` reaches it.
};
/// @brief Fly the three jumps and work out their heights and equivalent drops. Costs three simulated
/// flights: for a tool, not per frame.
JumpSummary jumpSummary(const Model& model);

} // namespace prkos::platformer
