// The props kept clear of the ground or an obstacle (private to prkos::biped). Ported from the
// prototype's src/actor/motion.js: propClear (propAdj is a per-attachment `WristAngles` in the caller's
// state, zero at first).
#pragma once
#include "prkos/motion/biped/body.hpp"
#include "prkos/motion/biped/functionRef.hpp"
#include "prkos/motion/biped/pose.hpp"
#include "prkos/motion/biped/props.hpp"
#include "prkos/motion/biped/tuning.hpp"

#include <optional>

namespace prkos::biped::detail {

/// @brief The least change of the wrist (flexion, deviation) and the forearm's twist that keeps
/// attachment `attachment` out of the ground - `ground` at a point's x near `yNear`, or flat at `yNear`
/// without one - or out of what `penetration` says is solid when given (world units, > 0: in it; sampled
/// finer: five points along the prop). Candidates around the kept change `kept`, nearest first: the first
/// that clears, else the least deep; turning at most `tuning.propRate` deg/s, back toward no change when
/// the ground lets it. `withHand`: the fist counts too. `r` is the pose as solved; its hand and forearm
/// joint parameters are changed in place.
/// @return How deep the prop still is (world units). Prototype: `propClear`.
double propClear(const Body& body, const Tuning& tuning, const Solved& r, Pose& pose,
                 std::optional<GroundQuery> ground, double yNear, int attachment, WristAngles& kept,
                 double dtSeconds, std::optional<PenetrationQuery> penetration, bool withHand);

} // namespace prkos::biped::detail
