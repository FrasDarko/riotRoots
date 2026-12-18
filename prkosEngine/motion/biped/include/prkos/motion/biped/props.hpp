/// @file
/// @brief What the hands hold kept out of obstacles: the least turn of the wrist and the forearm that
/// clears it.
/// @details A generator that places the body without its props (the roll, the wall slide) or that does
/// not know about them keeps each held thing out of the ground or a wall by changing the wrist's flexion
/// and deviation and the forearm's twist (`WristAngles`), turning at most `Tuning::propRate` deg/s so the
/// prop does not snap from side to side. The change is kept between frames, one per attachment, and goes
/// back toward none once the prop is clear. `propFree` is the form for a pose made elsewhere (the bat
/// turning back in the fingers between generators).
///
/// @code
///   using namespace prkos::biped;
///   std::array<WristAngles, prkos::rig::maxAttachments> kept{}; // the caller's state
///   const int bat = body.attachment("bat");
///   auto wall = [&](prkos::math::Vec3 c, double radiusCm) {
///       return c.x + radiusCm * body.unitsPerCm() - wallX;      // > 0: beyond the wall
///   };
///   double left = propFree(body, tuning, pose, bat, kept[bat], dt, wall); // the wrist turned
/// @endcode
#pragma once
#include "prkos/motion/biped/body.hpp"
#include "prkos/motion/biped/functionRef.hpp"
#include "prkos/motion/biped/pose.hpp"
#include "prkos/motion/biped/tuning.hpp"

namespace prkos::biped {

/// @brief Angles of a hand against its forearm (deg): the wrist's flexion `f` and deviation `d` (the hand
/// joint's first two parameters) and the forearm's twist `w` (its third). The prototype's `{ f, d, w }`.
struct WristAngles {
    double f = 0;
    double d = 0;
    double w = 0;
};

/// @brief Keeps attachment `attachment` out of what `penetration` says is solid by the wrist and the
/// forearm of the hand that holds it, the fist counted too; `kept` is the change kept between frames.
/// The pose's hand and forearm joint parameters are changed in place.
/// @return How deep the prop still is (world units, > 0: in it). Prototype: `propFree`.
double propFree(const Body& body, const Tuning& tuning, Pose& pose, int attachment, WristAngles& kept,
                double dtSeconds, PenetrationQuery penetration, const SolveOptions& options = {});

} // namespace prkos::biped
