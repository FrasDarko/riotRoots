// Private to prkos::platformer: the questions the body's rules ask the level around the box, and the
// steep-ground decisions built on them. Game units, y downwards; angles in degrees.
#pragma once
#include "prkos/collision/solidQuery.hpp"
#include "prkos/motion/platformer/body.hpp"
#include "prkos/motion/platformer/model.hpp"
#include "prkos/motion/platformer/step.hpp"

#include <optional>

namespace prkos::platformer::detail {

// The top of the ground on the vertical through x near the height yNear: up while inside the level (at
// most `up`), else down (at most `down`); nothing when it is further than asked.
std::optional<double> surfaceAt(collision::SolidQuery solid, double x, double yNear, double up, double down);

// The slope between two points, positive rising from xa toward xb (the surface up to 40 units above or
// below y); nothing where either has no ground.
std::optional<double> riseDeg(collision::SolidQuery solid, double xa, double xb, double y);

// The ground's fall toward side s over n units from x0 (positive down), walked in 2 unit steps; nothing
// where it is not a slope: no ground, or a step down steeper than 75 degrees (a ledge's drop is a fall,
// not a slide).
std::optional<double> fallRunDeg(collision::SolidQuery solid, double x0, int s, int n, double y);

// The body's box of the given height (the standing one for 0) at bottom centre (x, y) touches the level.
bool hit(collision::SolidQuery solid, const Params& params, double x, double y, double height);

// A wall beside the standing box on side s: solid just past its edge over its upper half (not a step at
// its feet), or a face that touches the box somewhere and leans away from it no more than ground too steep to
// climb does.
bool wallAt(collision::SolidQuery solid, const Params& params, math::Vec2 position, int s);

// How far from the box a wall that can be jumped off stands on side s: rock within `Params::wallReachShare`
// beside the middle of the body, which leans no more than `Params::wallLeanMaxDeg` when its roughness is
// evened out; nothing where there is none.
std::optional<double> wallInReach(collision::SolidQuery solid, const Params& params, math::Vec2 position,
                                  int s);

// Nothing under the box on its side s for as far as ground too steep to climb falls there.
bool fallsAway(collision::SolidQuery solid, const Params& params, math::Vec2 position, int s, double height);

// From the box's corner on side s the rock goes on up, steeper than any that is climbed.
bool steepFaceBeside(collision::SolidQuery solid, const Params& params, math::Vec2 position, int s);

// The box at `position` rests by one corner on a face too steep to climb, not on ground: the rock goes on up
// beyond the corner, and a little away from it the box could fall on. The side the rock is on, or 0.
int steepFaceUnder(collision::SolidQuery solid, const Params& params, math::Vec2 position, double height);

// Just ahead of the box on side dir, over two lengths of 5 units, the ground is steeper than any that is
// climbed, or goes up out of sight. (A step's front is steep over the first only.)
bool steepRiseAhead(collision::SolidQuery solid, const Params& params, math::Vec2 position, int dir);

// Beyond a steep foot of at most 6 units along on side dir, the ground is climbed.
bool climbBeyond(collision::SolidQuery solid, const Params& params, math::Vec2 position, int dir);

// Going `along` in this step has taken the box over the edge of such a face: to rest at `position` it had to
// come down by `drop`, more than a slope that is climbed falls over that way, and beside it the fall goes on.
bool overSteepEdge(collision::SolidQuery solid, const Params& params, math::Vec2 position, double drop,
                   double along, double height);

// The time until the body, flying on ballistically from where it is, has a wall beside it on side s;
// nothing if it lands first or not within `seconds`.
std::optional<double> wallAhead(collision::SolidQuery solid, const Params& params, const Body& body, int s,
                                double seconds);

// The climb for the move asked (dir: -1, 0, +1), reading the climb the body was on; sets
// body.steepWallAhead.
std::optional<ClimbContact> climbOf(Body& body, const Params& params, collision::SolidQuery solid, int dir);

// The slide for the move asked, reading the slide the body was on.
std::optional<SlideContact> slideOf(const Body& body, const Params& params, collision::SolidQuery solid,
                                    int dir);

// The limbs' cycle of the climb the body is on.
struct ClimbRate {
    double speed;      // the base speed along the slope, m/s
    double climbShare; // 0 the walk .. 1 the climb's rhythm
    double lengthCm;   // slope per cycle
    double frequency;  // cycles a second
    double duty;
};
// Precondition: body.climb and body.climbBaseSpeed are set.
ClimbRate climbRate(const Body& body, const Model& model, WalkCycleQuery walkCycle);

} // namespace prkos::platformer::detail
