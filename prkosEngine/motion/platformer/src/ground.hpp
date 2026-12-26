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

// THE SLOPE OF THE GROUND is never read at a point, where a chip of rough rock says anything: it is the slope
// of the straight line through the ground `Params::slopeReach` either way of x. Degrees, positive rising to
// the right. A step or a wall is no slope. Where the ground ends nothing more is averaged; past an edge on
// the side `levelPast` (+1, -1; 0: neither) it counts as going on level: who climbs up to that edge comes to
// a top.
double averageRiseDeg(collision::SolidQuery solid, const Params& params, double x, double y,
                      int levelPast = 0);

// The ground around x evened out as the drawn body rides on it: smoothed by a Gaussian of 6 units.
struct DrawnGround {
    double rise = 0;  // up over along, positive rising to the right
    double below = 0; // from the box's bottom, resting on the highest ground under it, down to it
};
DrawnGround drawnGround(collision::SolidQuery solid, const Params& params, double x, double y);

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

// From the box on side dir on, over `Params::slopeReach`, the ground is on average steeper than
// `steepestDeg`, or goes up out of sight: a wall.
bool steepRiseAhead(collision::SolidQuery solid, const Params& params, math::Vec2 position, int dir,
                    double steepestDeg);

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

// How far along a slope of this angle a planted foot can be from its lowest place to its highest, cm.
double legRoomCm(double angleDeg);

// The climb for the move asked (dir: -1, 0, +1), reading the climb the body was on; sets
// body.steepWallAhead.
std::optional<ClimbContact> climbOf(Body& body, const Params& params, collision::SolidQuery solid, int dir);

// The slide for the move asked, reading the slide the body was on.
std::optional<SlideContact> slideOf(const Body& body, const Params& params, collision::SolidQuery solid,
                                    int dir);

// The limbs' cycle of the climb the body is on.
struct ClimbRate {
    double speed;     // the base speed along the slope, m/s
    double pushShare; // 0 an even speed .. 1 the climb's rhythm
    double lengthCm;  // slope per cycle
    double frequency; // cycles a second
    double duty;
};
// Precondition: body.climb and body.climbBaseSpeed are set.
ClimbRate climbRate(const Body& body, const Model& model, WalkCycleQuery walkCycle);

} // namespace prkos::platformer::detail
