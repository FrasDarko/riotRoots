/// @file
/// @brief The crawler's motion: a heavy four-legged walking machine steered over floors, walls and
/// ceilings and carried there by its legs.
/// @details The steering points a way; each foot finds a foothold on whatever surface its leg reaches;
/// the body's place and roll are the rigid fit of the neutral stance onto the feet's support, turned
/// toward the mean of the surfaces it stands on. So it turns onto a wall as its front feet step onto
/// it, goes round the end of a slab, and spans a chimney with its feet on both walls. Gripping needs
/// two feet in reach. A ghost of the body follows the way ahead to steer it and aim the feet.
/// DriveTuning::adaptiveGait enables a gallop on clear surfaces, with staggered contacts
/// on walls and ceilings. When the strip ends, the legs resume seeking individual holds.
///
/// The level is a 2D profile drawn the same at every depth; a foot at depth z stands where its drawn
/// point meets the profile, so the projection is part of the input.
///
/// Units: world game units of 4 cm, y downwards, z away from the viewer (see pose.hpp); seconds.
/// `step` allocates nothing and touches only the state it is given, so several machines, or one
/// machine and copies of it predicted ahead, may be stepped from different threads.
///
/// @code
///   using namespace prkos::crawler;
///   const Rig rig = build(Dimensions{});
///   State state;
///   place(state, 130, 78);
///   // every fixed step of at most 1/120 s:
///   StepInput input{.level = solidMap, .dtSeconds = 1.0 / 120, .steerX = 1, .speed = 75,
///                   .gravity = 2200, .maxFallSpeed = 1100};
///   const Pose& pose = step(rig, state, input);
/// @endcode
#pragma once
#include "prkos/collision/solidQuery.hpp"
#include "prkos/math/oblique.hpp"
#include "prkos/motion/crawler/pose.hpp"
#include "prkos/motion/crawler/rig.hpp"
#include "prkos/motion/crawler/state.hpp"

#include <optional>

namespace prkos::crawler {

/// @brief What one step needs from the game.
struct StepInput {
    collision::SolidQuery level; ///< The level's profile, in world units. Borrowed for the call.
    /// The step's length; more than 0.05 s is taken as 0.05. Zero only makes the pose of a machine that
    /// has none yet.
    double dtSeconds = 0;
    /// The way to go as pointed on the screen, each from -1 to 1 (y downwards). Within 67 degrees of
    /// the body's own direction it means "along the surface I am on", and keeps meaning that round a
    /// corner while it is held unchanged; otherwise the body goes as pointed.
    double steerX = 0;
    double steerY = 0;
    bool letGo = false;       ///< Let go of a wall or a ceiling; acts when it turns true.
    double speed = 25;        ///< The speed it is steered at, u/s.
    double acceleration = 75; ///< u/s^2 at the tuning's reference mass; a heavier machine gets less.
    double clingDeg = 180;    ///< It holds to surfaces up to this steep from the world's up; 180: any.
    double swingSeconds = 0;  ///< The player's gait settings (GaitOptions); zero: the rig's own.
    double stepShare = 0;
    math::ObliqueProjection projection{.shearX = 0, .shearY = 0.4}; ///< How the scene is drawn.
    double gravity = 0;      ///< The game's gravity while it falls, u/s^2.
    double maxFallSpeed = 0; ///< Its fastest fall, u/s; zero: no limit.
    /// Controller speeds after this tick, in u/s along the surface. The drive
    /// chooses braking on release or reversal using its latched steering.
    struct SpeedProfile {
        double moving;
        double braking;
        double maximum;
    };
    std::optional<SpeedProfile> profile = std::nullopt;
    /// Ask for a running jump on this tick only. Height in world units above take-off.
    /// Requires positive gravity and floor support. Zero leaves the gait alone.
    double jumpHeight = 0;
};

/// @brief Advance the machine by one step and return where it is.
/// @details The first step after `place` puts the feet on the level. The returned pose is the one kept
/// in `state.pose`.
/// @note A step of zero length returns the state's last pose unchanged when it has one, also right
/// after `place`: the pose at the new place comes with the next step of a positive length.
const Pose& step(const Rig& rig, State& state, const StepInput& input);

} // namespace prkos::crawler
