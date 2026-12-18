// Limbs placed by inverse kinematics onto surfaces, and the searches they use (private to prkos::biped).
// Ported from the prototype's src/actor/motion.js: kneeDir, footPitch, legToTip, armToWrist, descend,
// layPalm. Used by the wall slide, the slope, the slide and the aerial.
#pragma once
#include "prkos/math/quaternion.hpp"
#include "prkos/math/vector.hpp"
#include "prkos/motion/biped/body.hpp"
#include "prkos/motion/biped/functionRef.hpp"
#include "prkos/motion/biped/pose.hpp"
#include "prkos/motion/biped/props.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <optional>
#include <span>

namespace prkos::biped::detail {

/// @brief The knee's direction off the hip-ankle line (unit, world) from a solved pose: the thigh's own
/// bend side (its local x) off that line, defined also for a straight leg; none when the thigh's x lies
/// along the line. Prototype: `kneeDir(r, s)`.
std::optional<math::Vec3> kneeDirection(const Solved& r, Side s);

/// @brief A foot's pitch about her lateral axis (deg, toes up) for its world rotation, seen toward
/// `towardX` (+1: +x). Prototype: `footPitch(rig, Rf, s, side)`.
double footPitch(const Body& body, math::Quat footWorld, Side s, double towardX);

/// @brief What `legToTip` is asked for. Prototype: its argument `o`.
struct LegToTip {
    SolveOptions solve{}; ///< The forward kinematics' options (`o.fo`).
    double side = 1;      ///< The side view the foot's pitch is seen in: +1 toward +x.
    /// The foot's world rotation, given: the ankle follows from the tip in one solve.
    std::optional<math::Quat> footWorld{};
    math::Quat templateFoot{}; ///< Without `footWorld`: the template foot's world rotation (`o.tplFootR`).
    double pitchDeg = 0;       ///< Without `footWorld`: the wanted pitch above the template foot's.
    double out = 0;            ///< The knee turned out by this x the hip's outward direction (`o.out`).
    math::Vec3 into{};         ///< World direction into the surface: the knee's pole.
    /// The knee's own direction coming in (`o.pole0`), into the pole by `w`.
    std::optional<math::Vec3> pole0{};
    double w = 1;
};

/// @brief What `legToTip` reached.
struct LegToTipResult {
    double cost = 0;        ///< The knee's depth in the surface (cm, when in) + 3 x the tip's distance.
    double kneeDepthCm = 0; ///< `depth` at the knee: > 0 in the surface.
    double tipOffCm = 0;    ///< The shoe tip's distance from its target.
    math::Quat thigh{};     ///< The rotations set into the pose.
    math::Quat shank{};
    math::Quat foot{};
};

/// @brief A leg to a shoe tip on a surface: the tip (the toes bent by the pose's toes joint) at `tip`,
/// the foot following the shank - only its dorsiflexion chosen, the nearest the ankle allows to the wanted
/// pitch (or the given world rotation) - the ankle where the tip lands, refined over the IK's shank until
/// the tip moves less than 2 mm; the knee bent toward `into` and turned out further while `depth(knee,
/// radius)` > 0; else the try with the least of the knee in the surface and the tip off. Sets the pose's
/// thigh, shank and foot rotations. Prototype: `legToTip(rig, r, pose, s, T, o)`.
LegToTipResult legToTip(const Body& body, const Solved& r, Pose& pose, Side s, math::Vec3 tip,
                        const LegToTip& options, DepthQuery depth);

/// @brief A turn-out kept between frames by `armToWrist`: the ladder's value in use, kept while it works,
/// a lower one taken only while the limb is `free` (moving) - a planted arm's elbow does not jump.
struct ArmMemo {
    std::optional<double> k{};
    bool free = false;
};

/// @brief An arm to a wrist target: `wrist(solved)` gives the target from the current solve (it may
/// follow the shoulder), the elbow bent toward `pole(k)` for k along `ladder` - the first whose elbow is
/// out of the surface (`depth(elbow, radius)` <= 0), else the least in it; the IK repeated over the new
/// solve (the clavicle follows the arm and moves the shoulder). Sets the pose's upper arm and forearm
/// rotations. Prototype: `armToWrist(rig, r, pose, fo, s, wrist, pole, ladder, depth, memo)`.
/// @pre `ladder` is not empty.
void armToWrist(const Body& body, const Solved& r, Pose& pose, const SolveOptions& options, Side s,
                FunctionRef<math::Vec3(const Solved&)> wrist, FunctionRef<math::Vec3(double k)> pole,
                std::span<const double> ladder, std::optional<DepthQuery> depth, ArmMemo* memo);

/// @brief Coordinate descent over the values of `a` within `box` (each a [low, high]), the steps halving:
/// each step size is tried up to four rounds, every value up and down. `a` is changed in place.
/// @return The cost at `a`. Prototype: `descend(a, box, cost, steps)`.
template <std::size_t N>
double descend(std::array<double, N>& a, const std::array<std::array<double, 2>, N>& box,
               FunctionRef<double(const std::array<double, N>&)> cost, std::span<const double> steps) {
    for (std::size_t k = 0; k < N; ++k) {
        a[k] = std::max(box[k][0], std::min(box[k][1], a[k]));
    }
    double c = cost(a);
    for (const double step : steps) {
        for (int rep = 0; rep < 4; ++rep) {
            bool moved = false;
            for (std::size_t k = 0; k < N; ++k) {
                for (const double sign : {1.0, -1.0}) {
                    std::array<double, N> b = a;
                    b[k] = std::max(box[k][0], std::min(box[k][1], b[k] + sign * step));
                    const double c2 = cost(b);
                    if (c2 < c - 1e-7) {
                        a = b;
                        c = c2;
                        moved = true;
                    }
                }
            }
            if (!moved) {
                break;
            }
        }
    }
    return c;
}

/// @brief `descend`'s steps when the prototype gives none.
inline constexpr std::array<double, 6> descendSteps{24, 12, 6, 3, 1.5, 0.75};

/// @brief An empty hand laid flat on a surface: the wrist's flexion and deviation and the forearm's twist
/// that put the fingers (the hand's -y) along `up` and the palm (+z for the left hand, -z for the right)
/// toward `into` (world, unit), by descent from `ref` within the joints' ranges and `limitDeg` of it; the
/// upper arm's world rotation, the forearm's first two angles and the wrist's twist given. Prototype:
/// `layPalm(rig, s, qU, fp, h2, up, into, ref, lim)`.
WristAngles layPalm(const Body& body, Side s, math::Quat upperarmWorld, std::array<double, 2> forearmAB,
                    double wristTwist, math::Vec3 up, math::Vec3 into, WristAngles ref, double limitDeg);

} // namespace prkos::biped::detail
