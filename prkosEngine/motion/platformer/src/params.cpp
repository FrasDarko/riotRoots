#include "prkos/motion/platformer/params.hpp"

#include "prkos/math/easing.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace prkos::platformer {
namespace {
constexpr double perMetre = unitsPerMetre;
constexpr double perCm = 0.25;

// The tuning tool's sliders, in its order: metres and seconds for people, units inside.
constexpr std::array<ParamSlider, 35> sliders = {{
    {&Params::runSpeed, "runSpeed", "Run speed", 1, 12, 0.1, perMetre, "m/s"},
    {&Params::walkSpeed, "walkSpeed", "Walk", 0.3, 3, 0.05, perMetre, "m/s"},
    {&Params::slopeAcceleration, "slopeAcceleration", "Accel. slopes", 5, 150, 1, perMetre, "m/s²"},
    {&Params::airAcceleration, "airAcceleration", "Accel. air", 5, 150, 1, perMetre, "m/s²"},
    {&Params::gravity, "gravity", "Gravity (falls)", 5, 150, 0.5, perMetre, "m/s²"},
    {&Params::releaseKeeps, "releaseKeeps", "Release keeps", 0.1, 1, 0.01, 1, "× v"},
    {&Params::maxFallSpeed, "maxFallSpeed", "Max fall speed", 5, 80, 0.5, perMetre, "m/s"},
    {&Params::stepUp, "stepUp", "Step-up", 0, 30, 1, perCm, "cm"},
    {&Params::coyoteSeconds, "coyoteSeconds", "Coyote time", 0, 0.3, 0.01, 1, "s"},
    {&Params::jumpBufferSeconds, "jumpBufferSeconds", "Jump buffer", 0, 0.3, 0.01, 1, "s"},
    {&Params::wallSlideSpeed, "wallSlideSpeed", "Wall slide", 0.5, 15, 0.1, perMetre, "m/s"},
    {&Params::wallJumpAwaySpeed, "wallJumpAwaySpeed", "Wall jump out", 2, 20, 0.1, perMetre, "m/s"},
    {&Params::wallJumpUpSpeed, "wallJumpUpSpeed", "Wall jump up", 2, 45, 0.1, perMetre, "m/s"},
    {&Params::rollFromDropMetres, "rollFromDropMetres", "Roll from drop", 0.2, 2, 0.05, 1, "m"},
    {&Params::climbSpeed, "climbSpeed", "Speed up the steepest", 0.5, 9, 0.1, perMetre, "m/s"},
    {&Params::climbMinDeg, "climbMinDeg", "Climb from", 10, 60, 1, 1, "°"},
    {&Params::climbMaxDeg, "climbMaxDeg", "Climb up to", 50, 85, 1, 1, "°"},
    {&Params::slideMinDeg, "slideMinDeg", "Slide from", 20, 70, 1, 1, "°"},
    {&Params::slideMaxSpeed, "slideMaxSpeed", "Slide speed", 1, 12, 0.1, perMetre, "m/s"},
    {&Params::slideRollSpeed, "slideRollSpeed", "Roll on down from", 1, 15, 0.1, perMetre, "m/s"},
    {&Params::leaveSlopeHeight, "leaveSlopeHeight", "Leave slope from", 0, 40, 1, perCm, "cm"},
    {&Params::aerialHeight, "aerialHeight", "Aerial height", 0.5, 4, 0.05, perMetre, "m"},
    {&Params::aerialMinSpeed, "aerialMinSpeed", "Aerial speed (min)", 0, 9, 0.1, perMetre, "m/s"},
    {&Params::crouchDeceleration, "crouchDeceleration", "Crouch slow-down", 2, 80, 0.5, perMetre, "m/s²"},
    {&Params::crouchHeight, "crouchHeight", "Crouch height", 1.22, 1.65, 0.01, perMetre, "m"},
    {&Params::wallReachShare, "wallReachShare", "Wall jump reach", 0, 0.5, 0.01, 1, "× height"},
    {&Params::wallLeanMaxDeg, "wallLeanMaxDeg", "Wall leans up to", 5, 45, 1, 1, "°"},
    {&Params::wallCoyoteSeconds, "wallCoyoteSeconds", "Wall jump late", 0, 0.3, 0.01, 1, "s"},
    {&Params::contactAheadSeconds, "contactAheadSeconds", "Jump waits for contact", 0, 0.2, 0.01, 1, "s"},
    {&Params::wallBackSeconds, "wallBackSeconds", "Back to the wall after", 0, 0.4, 0.01, 1, "s"},
    {&Params::wallJumpSecondKeeps, "wallJumpSecondKeeps", "Second jump on a wall", 0, 1, 0.01, 1, "× v"},
    {&Params::wallJumpLaterKeeps, "wallJumpLaterKeeps", "Further jumps on it", 0, 1, 0.01, 1, "× v"},
    {&Params::climbAcceleration, "climbAcceleration", "Accel. uphill", 5, 150, 1, perMetre, "m/s²"},
    {&Params::fullSpeedDeg, "fullSpeedDeg", "Full speed up to", 0, 45, 1, 1, "°"},
    {&Params::slopeReach, "slopeReach", "Slope averaged over ±", 20, 200, 5, perCm, "cm"},
}};

// The crouch's depth against the top of the head, cm, the highest of a crouched walk cycle [M]. 1.2 is
// the deepest: at 1.4 the swinging knee passed its limit and the soles sank 12 cm into the ground.
struct CrouchTop {
    double depth;
    double topCm;
};
constexpr std::array<CrouchTop, 7> crouchTops = {
    {{0, 175.1}, {0.2, 167.9}, {0.4, 160}, {0.6, 151.2}, {0.8, 141.5}, {1, 131.2}, {1.2, 120.5}}};
} // namespace

std::span<const ParamSlider> paramSliders() {
    return sliders;
}

double speedUphill(const Params& params, double wanted, double riseDeg) {
    const auto along = [&](double deg) { return wanted / std::cos(deg * std::numbers::pi / 180); };
    if (riseDeg <= params.fullSpeedDeg) {
        return along(riseDeg);
    }
    const double fast = along(params.fullSpeedDeg);
    const double steepness = (riseDeg - params.fullSpeedDeg) / (params.climbMaxDeg - params.fullSpeedDeg);
    return fast + (std::min(fast, params.climbSpeed) - fast) * math::smoothstep(steepness);
}

double crouchDepthForHeight(double boxHeightUnits) {
    // The drawn top sits 1 cm under the box's, as upright (175 in 176) and in the default crouch.
    const double top = boxHeightUnits * 4 - 1;
    const auto& T = crouchTops;
    if (top >= T[0].topCm) {
        return 0;
    }
    for (std::size_t i = 1; i < T.size(); ++i) {
        if (top >= T[i].topCm) {
            return T[i - 1].depth +
                   (T[i].depth - T[i - 1].depth) * (T[i - 1].topCm - top) / (T[i - 1].topCm - T[i].topCm);
        }
    }
    return T.back().depth;
}

} // namespace prkos::platformer
