/// @file
/// @brief Every number that shapes a crawler: its dimensions and the tables of its stance, gait, body,
/// footholds, drive and look-ahead.
/// @details A crawler is a heavy walking machine on four long sprawled legs. `Dimensions` is what a
/// designer changes to make another machine; `Tuning` is how any such machine moves. Both are plain
/// data a tool can edit: `build` (rig.hpp) copies them into the rig it returns, so a change takes
/// effect by building the rig again, which is cheap.
///
/// Units: model lengths are centimetres, world lengths are game units of 4 cm ("u", y downwards),
/// times are seconds. A source in brackets says where a number comes from: [M] measured, [D] derived or
/// tuned by eye, with the author and year of the work it rests on.
///
/// @code
///   prkos::crawler::Dimensions big{.size = 1.5, .massKg = 400};
///   prkos::crawler::Tuning tuning;
///   tuning.gait.swingSeconds = 0.2;                      // slower legs
///   prkos::crawler::Rig rig = prkos::crawler::build(big, tuning);
/// @endcode
#pragma once
#include "prkos/math/vector.hpp"

namespace prkos::crawler {

/// @brief The machine's lengths in centimetres at size 1, and its mass.
struct Dimensions {
    double size = 1;          ///< Scales every length.
    double femurCm = 50;      ///< Upper leg: hip to knee.
    double tibiaCm = 95;      ///< Lower leg: knee to sole, along the neutral stance.
    double coxaCm = 6;        ///< The short link between the hip's yaw joint and the femur.
    double ankleCm = 7;       ///< Height of the passive ankle over the claws' contact.
    double bodyLengthCm = 70; ///< The case, along its +x end.
    double bodyWidthCm = 40;  ///< The case, in depth.
    double bodyHeightCm = 24; ///< The case, along its up.
    double massKg = 195;      ///< Heavier machines sway slower, sag more and speed up less.
};

/// @brief The neutral stance as joint angles, so that the heights follow the leg lengths.
struct StanceTuning {
    double femurDeg = 40; ///< The femur's rise from the horizontal, hip to knee.
    double tibiaDeg = 70; ///< The tibia's fall from the horizontal, knee to foot.
    double splayDeg = 20; ///< The legs' spread from the body's long axis, seen from above.
};

/// @brief The gait: one clock, each leg lifting at its offset in the cycle and swinging for a fixed
/// time, the stance shortening with the speed.
struct GaitTuning {
    double strideFactor = 2.3;   ///< Stride length over hip height = 2.3 Fr^0.3 [M, Alexander 1976].
    double strideExponent = 0.3; ///< The exponent of the Froude number in the same law.
    double slowestFroude = 0.01; ///< The Froude number of the slowest cycle; slower, steps shorten [D].
    /// Duty factor of the regular crawl, one leg up at a time: statically stable in the band 0.75 to
    /// 0.83 [M, McGhee & Frank 1968].
    double dutyWalk = 0.8;
    double dutyTrot = 0.5; ///< Duty factor of the trot, the diagonal pairs.
    /// A leading leg lifts this share of a cycle after the trailing one on its side: the lateral
    /// sequence walk [M, Hildebrand 1965].
    double lagWalk = 0.25;
    double lagTrot = 0.5; ///< The same lag in the trot.
    double stepMax = 0.6; ///< The stance's longest travel, of the neutral horizontal reach [D].
    /// The swing's time at size 1 (it grows with the square root of the size). The same at every speed:
    /// the stance sets the speed [D, Halbertsma 1983].
    double swingSeconds = 0.15;
    double liftOff = 0.15; ///< A swinging foot is carried from this share of the swing on [D].
    double plant = 0.2;    ///< And has arrived this share before the swing's end [D].
    double rise = 0.35;    ///< It is up after this share of the swing [D].
    double fall = 0.4;     ///< And comes down over this last share [D].
    double lift = 0.2;     ///< The swing's least lift, of the knee's height [D].
    double clearance =
        0.06; ///< Kept over the level between lift-off and touchdown, of the knee's height [D].
    double tolerance = 0.09;       ///< Standing: a foot this far from its place, of the reach, steps [D].
    double retarget = 0.75;        ///< A swing is aimed anew until this share of it [D].
    double minSwingSeconds = 0.06; ///< The shortest swing [D].
    double airReach = 0.35; ///< A foot in the air reaches this far below its place, of the ride height [D].
    /// After a quarter of a swing, an aim further than this from the present one (of the reach) is taken
    /// only if the present footing is gone [D].
    double jump = 0.25;
    /// A foot meeting the level in the air stands only if its leg still reaches it this much later [D].
    double letGoSeconds = 0.06;
    double softCm = 6; ///< The band inside a leg's length and fold where it comes to its limit softly [D].
    /// A swing takes longer where its length over its nearest pass by the hip exceeds this (flat ground
    /// at 2.5 m/s reaches 1.33) [D].
    double turn = 1.35;
    double turnMax = 3; ///< The most a swing is lengthened by, as a factor [D].
    /// A foot let go at its leg's limit is eased onto the circle it is dragged on through this time [D].
    double dragTauSeconds = 0.025;
};

/// @brief The body on its legs: springs, the dip of each touchdown, posture at speed, anticipation.
struct BodyTuning {
    double sagCm = 3;             ///< Static sag on four legs at the reference mass; more with legs up [D].
    double omega = 16;            ///< Natural frequency of the body on its legs, rad/s (about 2.5 Hz) [D].
    double zeta = 0.55;           ///< Its damping ratio: a little overshoot [D].
    double referenceMassKg = 195; ///< The mass the spring rates and the acceleration are given for.
    double rollOmega = 9;         ///< The roll's follower, rad/s [D].
    double nodDegPerMps2 = 1.5;   ///< Nose up per m/s^2 of the steering's acceleration [D].
    double sway = 0.6;            ///< The crawl's shift toward the feet it stands on, as a share [D].
    double swayOmega = 7;         ///< The shift's follower, rad/s [D].
    double swayMax = 0.12;        ///< The largest shift, of the reach [D].
    /// A touchdown's dip per m/s of the body's speed, cm at size 1: the spring-mass leg [D, Blickhan
    /// 1989].
    double bobCmPerMps = 1.2;
    double bobRollDegPerMps = 1.2; ///< The roll toward the leg that came down, per m/s [D].
    double bobMaxMps = 2.5;        ///< The dip grows no further above this speed [D].
    double bobRise = 0.4;          ///< The share of the dip's time going down [D].
    double crouchCm = 4;           ///< Lower at speed, where the way goes on straight [D].
    double leanDeg = 3;            ///< And leaning into the way [D].
    double postureFromMps = 1;     ///< The speed where crouch and lean start to ease in [D].
    double postureToMps = 2.5;     ///< The speed where they are full [D].
    /// Shift along the body per m/s^2 of the steering's acceleration, cm: held back starting, carried
    /// on stopping (follow-through) [D, Lasseter 1987].
    double inertCmPerMps2 = 1.5;
    double inertMaxCm = 5;                ///< The largest such shift [D].
    double inertOmega = 8;                ///< Its follower, rad/s [D].
    double inertZeta = 0.6;               ///< And damping ratio [D].
    double anticipationCm = 4;            ///< Crouch before the way rises ahead [D].
    double anticipationTauSeconds = 0.15; ///< Filter of the crouch and of the posture [D].
    double anticipationNear =
        6;                ///< A rise within this many units ahead lets the crouch go: the body is on it [D].
    double faceOmega = 9; ///< The facing's follower, rad/s [D].
    double gearTurnsPerCycle = 0.5; ///< Turns of the clockwork's main gear per gait cycle (for a model) [D].
    double gearTauSeconds = 0.15;   ///< The lag of the gears' speed behind the clock's rate [D].
};

/// @brief Where a leg looks for a foothold: straight under the place, along the line from its hip, then
/// round an arc about the hip.
struct FootholdTuning {
    double down0 = 0.5;   ///< The cast under the place starts this far above it, of the ride height [D].
    double down1 = 1;     ///< And ends this far below it, of the ride height [D].
    double reach = 0.9;   ///< A foothold is no further from the hip than this share of the leg's length [D].
    double near = 0.3;    ///< Nor nearer than this share [D].
    double faceDeg = 125; ///< Its surface faces the body: the normal within this angle of the body's up [D].
    double arcUpDeg = 25; ///< The arc starts this far above the leg's way out [D].
    double arcSweepDeg = 200; ///< And turns down past under the body by this much [D].
    double arcStepDeg = 10;   ///< In chords of this angle [D].
    double side =
        0.15; ///< A foothold is no further than this share of the leg to the other side of the hip [D].
};

/// @brief How the steering moves the body over its feet.
struct DriveTuning {
    /// The steering follows the body's surface when it points within this cosine of the body's own
    /// direction (67 degrees); otherwise it is taken as pointed [D].
    double latch = 0.38;
    int keep = 2; ///< The body goes no further than this many legs still reach their footholds (>= 1) [D].
    double fitOmega = 14;       ///< The body follows the fit of its feet, rad/s at the reference mass [D].
    double noGripSeconds = 0.3; ///< After letting go, the feet hold nothing for this long [D].
    double letGoSpeed = 3;      ///< Pushed off the surface at this speed, u/s [D].
    double raise = 0.8; ///< The case is raised over an edge by at most this share of the ride height [D].
    double raiseSeconds = 0.15;    ///< And this long before it gets there [D].
    double raiseRate = 10;         ///< At this many u/s per unit still to rise [D].
    double raiseTauSeconds = 0.05; ///< Through a filter of this time [D].
    double brake = 2;              ///< It slows this many times as hard as it speeds up [D].
    double creep = 0.3;            ///< And keeps this share of its speed at the end of its way [D].
    double catchSpeed = 25; ///< Holding on again, it keeps at most this speed along the surface, u/s [D].
    double hangFrom = 0.2;  ///< The down component of the body's up where hanging starts to slow it [D].
    double hangTo = 0.7;    ///< And where it is fully slowed [D].
    /// Run on connected surfaces, transferring weight at corners and gaps.
    /// The original crawl keeps at least two feet down and walks under overhangs.
    bool adaptiveGait = false;
    double hangSpeed = 30; ///< The fastest it goes hanging, u/s at size 1: three feet always hold [D].
};

/// @brief The way ahead: a ghost of the body walked on over the level by the same rules.
struct WayTuning {
    double stepLength = 2; ///< One step of the ghost, u [D].
    int steps = 24;        ///< The most steps; at most `maxWayPoints - 1` (pose.hpp) are taken [D].
    double look = 3;       ///< The drive follows the way's direction this far on, u [D].
    double stall = 0.3;    ///< A step that moves the ghost less than this share of itself ends the way [D].
};

/// @brief The seat on top of the body where a rider sits, in the model frame at size 1.
struct Cradle {
    math::Vec3 centreCm{19, 10, 0};
    double halfLengthCm = 8;
    double halfWidthCm = 12;
};

/// @brief All of a crawler's tuning tables.
struct Tuning {
    StanceTuning stance;
    GaitTuning gait;
    BodyTuning body;
    FootholdTuning foothold;
    DriveTuning drive;
    WayTuning way;
    Cradle cradle;
};

} // namespace prkos::crawler
