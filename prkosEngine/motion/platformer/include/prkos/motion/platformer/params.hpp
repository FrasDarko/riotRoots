/// @file
/// @brief The numbers a platformer character's body moves by, and how a tuning tool shows them.
/// @details `Params` is every speed, time and angle of the body's rules (see step.hpp), with the values
/// the movement was tuned at. Lengths are game units (1 unit = 4 cm, 25 to a metre), y downwards, times
/// seconds, angles degrees. `paramSliders` lists the parameters a tool edits with a slider, in the units
/// a person reads (metres, centimetres), and the range of each.
///
/// @code
///   prkos::platformer::Params params;
///   params.runSpeed = 8 * prkos::platformer::unitsPerMetre;             // 8 m/s
///   for (const auto& slider : prkos::platformer::paramSliders()) {
///       double shown = params.*slider.member / slider.unitsPerDisplayUnit;   // "9.6" for "Run speed", m/s
///   }
/// @endcode
#pragma once
#include <span>
#include <string_view>

namespace prkos::platformer {

/// Game units in a metre: the body's lengths are in units of 4 cm.
inline constexpr double unitsPerMetre = 25;

/// @brief The body's parameters. One member per number; "tool:" gives the tuning slider's range.
struct Params {
    // ---- the box
    /// The box's width, units (72 cm).
    double width = 18;
    /// The standing box's height, units (176 cm: the character's drawn top is 1 cm under it).
    double height = 44;

    // ---- along the ground and through the air
    /// Top running speed, units/s (9.6 m/s). The way up to it and down from it: the run's speed curve.
    /// Tool: 1 to 12 m/s.
    double runSpeed = 240;
    /// Walking speed (the walk asked for), units/s (1.4 m/s). Tool: 0.3 to 3 m/s.
    double walkSpeed = 35;
    /// The rate a slide is steered at, units/s^2 (104 m/s^2): 0.3 of it pressing down the slope, 0.5 of it
    /// against, or to stop what goes up it. The speed on level ground follows the speed curves instead.
    /// Tool: 5 to 150 m/s^2.
    double slopeAcceleration = 2600;
    /// The rate the horizontal speed follows the input in the air, units/s^2 (60 m/s^2).
    /// Tool: 5 to 150 m/s^2.
    double airAcceleration = 1500;
    /// Gravity of every fall that no jump curve drives, units/s^2 (88 m/s^2). Tool: 5 to 150 m/s^2.
    double gravity = 2200;
    /// The take-off speed of a plain ballistic jump, units/s. The jumps follow their height curves; this
    /// only sizes what a released jump key leaves of a ballistic rise (a wall jump's): no faster up than
    /// `ballisticJumpSpeed * releaseKeeps`.
    double ballisticJumpSpeed = 720;
    /// The fastest fall, units/s (44 m/s). Tool: 5 to 80 m/s.
    double maxFallSpeed = 1100;
    /// The highest step walked up without a jump, units (56 cm), tried in whole units; also how far down
    /// the body is kept on ground that drops away under it. Tool: 0 to 30 cm.
    double stepUp = 14;
    /// How long after walking off an edge a jump still counts as from the ground, s. Tool: 0 to 0.3 s.
    double coyoteSeconds = 0.09;
    /// How long a jump asked for in the air waits for the ground, s. Tool: 0 to 0.3 s.
    double jumpBufferSeconds = 0.12;
    /// What a released jump key keeps of the rise: its remaining time times this, its remaining height
    /// times this squared (so the speed drops to this share). Tool: 0.1 to 1.
    double releaseKeeps = 0.42;

    // ---- the wall
    /// The speed of a slide down a wall pressed against, units/s (3.6 m/s). Tool: 0.5 to 15 m/s.
    double wallSlideSpeed = 90;
    /// The braking of a faster fall down to the wall slide's speed, on top of gravity, units/s^2.
    double wallFriction = 5000;
    /// A wall jump's speed away from the wall, units/s (9.2 m/s). Tool: 2 to 20 m/s.
    double wallJumpAwaySpeed = 230;
    /// A wall jump's speed upwards, units/s (25.6 m/s). Tool: 2 to 45 m/s.
    double wallJumpUpSpeed = 640;
    /// What the second and every further jump off the same wall keeps of that speed: the heights are
    /// 75 % and 50 % of the first. The ground or the wall across makes the next one whole again.
    /// Tool: 0 to 1.
    double wallJumpSecondKeeps = 0.866;
    double wallJumpLaterKeeps = 0.707; ///< See `wallJumpSecondKeeps`. Tool: 0 to 1.
    /// How long after a wall jump the input takes to get its hold back, s: away from the wall it has all of
    /// it at once, back to the wall and let go it returns evenly from none. Tool: 0 to 0.4 s.
    double wallBackSeconds = 0.15;
    /// How far from the box a wall can be jumped off, share of the standing height. Tool: 0 to 0.5.
    double wallReachShare = 0.2;
    /// A wall has to stand beside this part of the body, shares of the standing height above the feet.
    double wallFromShare = 0.3;
    double wallToShare = 0.7; ///< See `wallFromShare`.
    /// A wall leans no more than this, degrees off upright, taken over all of that part (rock is rough).
    /// Tool: 5 to 45.
    double wallLeanMaxDeg = 25;
    /// How long after leaving a wall's reach a jump still pushes off it, s. Tool: 0 to 0.3 s.
    double wallCoyoteSeconds = 0.1;
    /// A jump asked for in a fall waits for ground or a wall that comes within this time, instead of being
    /// spent on the double jump, s. Tool: 0 to 0.2 s.
    double contactAheadSeconds = 0.08;
    /// How far ahead a wall jump looks for a wall across (the time its flight takes to get beside one is
    /// reported to the animation, which must have turned by then), s. The animation's longest turn of the
    /// aerial off a wall.
    double wallAheadSeconds = 0.6;

    // ---- the slope of the ground
    /// How far either way of a place the ground is averaged for its slope, units (80 cm): a chip of rough
    /// rock is no slope. Tool: 20 to 200 cm.
    double slopeReach = 20;

    // ---- steep ground: climbing up it
    /// The speed of a run along the steepest slope that is climbed, units/s (7 m/s); on ground less steep it
    /// is faster (`speedUphill`). Tool: 0.5 to 9 m/s.
    double climbSpeed = 175;
    /// The rate the speed along the slope follows what is asked, units/s^2 (40 m/s^2). Tool: 5 to 150 m/s^2.
    double climbAcceleration = 1000;
    /// Up to this angle a run goes on as fast across as on level ground, degrees. Tool: 0 to 45.
    double fullSpeedDeg = 25;
    /// Ground from this angle on is climbed: the legs reach up it, on the steepest the hands too, degrees.
    /// Below it she runs. Tool: 10 to 60.
    double climbMinDeg = 20;
    /// Once climbing she goes on with it until the ground is this much less steep, or half of it steeper than
    /// `climbMaxDeg`, degrees: rough ground does not turn the climb on and off.
    double climbKeepDeg = 8;
    /// Ground steeper than this is a wall: not climbed, no step up into it, degrees. Tool: 50 to 85.
    double climbMaxDeg = 70;
    /// On ground up to this angle she stands upright, on steeper ground she holds on, degrees.
    static constexpr double standsMaxDeg = 47;

    // ---- steep ground: sliding down it, and leaving it
    /// Ground falling away by this angle or more is slid down, degrees. Tool: 20 to 70.
    double slideMinDeg = 35;
    /// The share of gravity along the slope that speeds a slide up.
    double slideGravityShare = 0.3;
    /// A slide speeds up to this along the slope, or to the speed it came with if that is more, units/s
    /// (5.6 m/s). Tool: 1 to 12 m/s.
    double slideMaxSpeed = 140;
    /// A slide faster than its cap comes down to it at this rate, units/s^2 (20 m/s^2).
    double slideDeceleration = 500;
    /// Not read by the body: while a slide is this fast along the slope the animation rolls on down it,
    /// units/s (6.8 m/s). Tool: 1 to 15 m/s.
    double slideRollSpeed = 170;
    /// Going over onto steeper ground so fast that the flight would part from it by this much, the body
    /// leaves the ground instead of being kept on it, units (12 cm). Tool: 0 to 40 cm.
    double leaveSlopeHeight = 3;
    /// Not read by the body: the animation rolls out of a landing from a drop of this height on, METRES.
    /// Tool: 0.2 to 2 m.
    double rollFromDropMetres = 0.75;

    // ---- the front aerial
    /// The height of the aerial's ballistic hop, units (1.8 m). Tool: 0.5 to 4 m.
    double aerialHeight = 45;
    /// The least speed along in an aerial, units/s (3 m/s). Tool: 0 to 9 m/s.
    double aerialMinSpeed = 75;

    // ---- crouching
    /// The crouched box's height, units (1.32 m); `crouchDepthForHeight` gives the pose's depth for it.
    /// Tool: 1.22 to 1.65 m.
    double crouchHeight = 33;
    /// The crouched walk's speed, units/s (1.1 m/s: walking with bent hips and knees, Johnson et al.
    /// 2021 [M]).
    double crouchSpeed = 28;
    /// Asked to crouch from a run, the body slows at this rate, units/s^2 (24 m/s^2: 9.6 m/s in 0.3 s,
    /// much faster than a sprinter brakes). Tool: 2 to 80 m/s^2.
    double crouchDeceleration = 600;
    /// Asked to crouch while faster than this, the body first slows and stays standing, units/s (1.9 m/s:
    /// the speed at which the animation's gait changes from the run to the walk; keep the two equal).
    double crouchBelowSpeed = 47.5;
};

/// @brief One parameter as a tuning tool shows it.
struct ParamSlider {
    double Params::* member;    ///< The parameter.
    std::string_view key;       ///< Stable identifier, for files and tests (camelCase, the member's name).
    std::string_view label;     ///< The slider's caption.
    double minimum;             ///< Lowest value, in display units.
    double maximum;             ///< Highest value, in display units.
    double step;                ///< The slider's step, in display units.
    double unitsPerDisplayUnit; ///< The member's value is the shown value times this.
    std::string_view unit;      ///< The display unit's name.

    /// @return How many decimals the shown value needs for its step.
    constexpr int decimals() const {
        return step >= 1 ? 0 : step >= 0.1 ? 1 : 2;
    }
};

/// @brief The parameters with a slider, in the tool's order. Parameters not listed have no range.
/// @note The step-up's default (56 cm) lies above its slider's range (30 cm), as in the prototype.
std::span<const ParamSlider> paramSliders();

/// @brief The speed along the ground up a slope: as fast across as on the level up to `fullSpeedDeg`, from
/// there evenly down to `climbSpeed` on the steepest that is climbed (what is slower than that stays as
/// slow).
/// @param wanted The speed asked for on level ground, units/s.
/// @param riseDeg The ground's angle, positive where it rises the way she goes, degrees.
/// @return Units/s along the slope; on level and falling ground `wanted` across it.
double speedUphill(const Params& params, double wanted, double riseDeg);

/// @brief The depth of the crouched pose (0 upright, 1 the default crouch, at most 1.2) whose drawn top
/// is 1 cm under a box of the given height.
/// @details From the top of the head measured through a crouched walk cycle of the prototype's 175 cm
/// character at seven depths [M]; between them linear. The animation's crouch uses this for
/// `Params::crouchHeight`, so the slider for the box sets the pose too.
/// @param boxHeightUnits The crouched box's height, units.
double crouchDepthForHeight(double boxHeightUnits);

} // namespace prkos::platformer
