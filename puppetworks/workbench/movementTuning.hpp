/// @file
/// @brief Everything the Curves page edits about how the batter moves, as one plain value, and what the
/// physics panel shows of it.
/// @details `MovementTuning` holds the numbers only - the body's parameters, both speed profiles, both
/// jump profiles and the climb's rhythm - so it can be compared, copied and written to a file without the
/// curves' sampled tables. `buildModel` turns it into the engine's `platformer::Model`; `refreshModel`
/// rebuilds only the curve objects whose numbers changed (rebuilding a curve samples it, which is not
/// for every frame).
///
/// @code
///   puppetworks::MovementTuning tuning;                         // the engine's tuned defaults
///   prkos::platformer::Model model = puppetworks::buildModel(tuning);
///   tuning.jump.jump.heightStatures = 1.5;
///   puppetworks::refreshModel(model, tuning);                   // the jump curves are rebuilt
///   for (const puppetworks::ParamGroup& group : puppetworks::paramGroups()) { ... }   // the sliders
///   puppetworks::PhysicsSummary summary = puppetworks::physicsSummary(model, 2);
/// @endcode
#pragma once
#include "prkos/motion/platformer/model.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace puppetworks {

/// @brief The movement's editable numbers.
struct MovementTuning {
    prkos::platformer::Params params{};
    prkos::platformer::SpeedProfiles speed{};
    prkos::platformer::JumpProfiles jump{};
    prkos::platformer::ClimbRhythmParams climb{};
};

/// @return The engine's model of the tuning.
prkos::platformer::Model buildModel(const MovementTuning& tuning);

/// @brief Bring a model up to the tuning: its parameters copied, and the speed curves, jump curves or
/// climb rhythm rebuilt where their numbers differ from what the model was built from.
/// @return Whether a curve object was rebuilt.
bool refreshModel(prkos::platformer::Model& model, const MovementTuning& tuning);

/// @brief A heading of the physics panel and its sliders, in the table's order.
struct ParamGroup {
    std::string_view title;
    std::vector<const prkos::platformer::ParamSlider*> sliders;
};

/// @return The sliders of `prkos::platformer::paramSliders()` under the sections of `Params`: ground and
/// air, the wall, landing, steep ground, the aerial; any slider of no section last, under "Other". Every
/// slider appears once, but for those of the crouch, which the game does not have.
const std::vector<ParamGroup>& paramGroups();

/// @brief What the parameters and the jump curves add up to, as the prototype's physics card says it.
struct PhysicsSummary {
    std::string jumps;    ///< "Jump: tap 1.60 m … hold 3.50 m, double +1.70 m"
    std::string landings; ///< "landing like a real drop of 1.31 m, ... (roll); rolls from 2 m/s"
};
/// @param rollSpeedMs The horizontal speed from which a landing rolls (`biped::Tuning::roll.v`).
PhysicsSummary physicsSummary(const prkos::platformer::Model& model, double rollSpeedMs);

} // namespace puppetworks
