/// @file
/// @brief A crawler's rig: the lengths, hips and neutral stance that follow from its dimensions, and
/// the gait it walks at a speed.
/// @details The model frame is centimetres: X to the body's +x end, Y up, Z to the right (toward the
/// viewer). The body walks either way and does not turn round, so "front" means the +x end. A leg is a
/// hip yaw joint at a corner of the case, a short coxa, the femur rising outward to the knee and the
/// tibia falling to a passive ankle over the foot: a sprawled leg, the knees the highest joints.
///
/// A rig is immutable: make another with `build` when a dimension or a tuning value changes.
///
/// @code
///   using namespace prkos::crawler;
///   const Rig rig = build(Dimensions{});
///   double boxWidthUnits = rig.widthCm * 0.25;               // 1 unit = 4 cm
///   GaitParams gait = gaitParams(rig, /*metres per second*/ 3.0);
///   // gait.kind == GaitKind::Trot, gait.cycleSeconds, gait.dutyFactor ...
/// @endcode
#pragma once
#include "prkos/math/vector.hpp"
#include "prkos/motion/crawler/tuning.hpp"

#include <array>
#include <cstddef>
#include <cstdint>

namespace prkos::crawler {

/// @brief The legs' order in every array of four.
enum Leg : std::size_t { LeftFront = 0, RightFront = 1, LeftHind = 2, RightHind = 3 };
inline constexpr std::size_t legCount = 4;

/// @return "LF", "RF", "LH" or "RH".
const char* legName(std::size_t leg);

/// @brief One leg's place on the body, in the model frame (cm).
struct LegRig {
    int forward = 1;      ///< +1 at the body's +x end, -1 at the other.
    int side = 1;         ///< +1 right (near the viewer), -1 left.
    math::Vec3 hip;       ///< The hip's yaw joint.
    math::Vec3 direction; ///< Unit vector of the leg's way out along the splay, level.
    math::Vec3 neutral;   ///< The foot's contact in the neutral stance.
};

/// @brief The thickness of a leg's parts (cm), for whatever draws or builds its model. Pairs are the
/// radius at the part's start and at its end.
struct LegRadii {
    double hip = 0;
    std::array<double, 2> femur{};
    double knee = 0;
    double cap = 0;
    std::array<double, 2> sleeve{};
    std::array<double, 2> shank{};
    double ankle = 0;
    std::array<double, 2> claw{};
    double clawLengthCm = 0;
};

/// @brief Everything about a crawler that does not change while it walks. Lengths are centimetres
/// with the size applied.
struct Rig {
    Dimensions dimensions; ///< What it was built from.
    Tuning tuning;         ///< How it moves.
    double size = 1;
    double femurCm = 0; ///< Hip to knee.
    double tibiaCm = 0; ///< Knee to ankle (the sole lies `ankleCm` further along the contact's normal).
    double coxaCm = 0;
    double ankleCm = 0;
    double bodyLengthCm = 0;
    double bodyWidthCm = 0;
    double bodyHeightCm = 0;
    double hipOffsetCm = 0; ///< The hips' height over the body's centre.
    std::array<LegRig, legCount> legs;
    double reachCm = 0;      ///< Hip to neutral foot, measured level.
    double rideHeightCm = 0; ///< The body's centre over the ground in the neutral stance.
    double hipHeightCm = 0;  ///< The hips over the ground: the height the gait scales with.
    double kneeHeightCm = 0; ///< The knees over the ground.
    double heightCm = 0;     ///< The machine's height: the knees' tops or the case's.
    double widthCm = 0;      ///< Its width: the feet's span with a step's room.
    double massKg = 0;
    double stepMaxCm = 0; ///< The stance's longest travel.
    Cradle cradle;        ///< The rider's seat, scaled by the size.
    LegRadii radii;
};

/// @brief Build the rig of a machine of the given dimensions.
Rig build(const Dimensions& dimensions, const Tuning& tuning = {});

/// @brief The pattern of contacts in one cycle.
enum class GaitKind : std::uint8_t { Crawl, Walk, Trot, Gallop };

/// @brief The gait at one speed.
struct GaitParams {
    double froude = 0;      ///< v^2 / (g h), h the hip height.
    double trotBlend = 0;   ///< 0 in the crawl, 1 in the trot.
    double gallopBlend = 0; ///< From diagonal pairs to staggered hind and fore pairs on open ground.
    double dutyFactor = 0;  ///< The share of a cycle a foot stands.
    double lag = 0;         ///< A leading leg's lift-off after the trailing one on its side, of a cycle.
    double strideCm = 0;    ///< The body's travel in one cycle.
    double cycleSeconds = 0;
    double longestCycleSeconds = 0; ///< The cycle no speed goes below; slower, the steps shorten.
    double stanceSeconds = 0;
    double swingSeconds = 0;
    /// The cycle of stepping in place: each foot its swing and a pause, one at a time.
    double restCycleSeconds = 0;
    GaitKind kind = GaitKind::Crawl;
};

/// @brief A player's gait settings laid over the rig's tuning; zero means the rig's own value.
struct GaitOptions {
    double swingSeconds = 0; ///< The swing's time at size 1.
    double stepShare = 0;    ///< The stance's longest travel, of the reach.
    bool openGround = false; ///< Allow a running stride on a verified strip of surface.
};

/// @brief The gait the rig walks at `speedMps` metres per second: the stride by dynamic similarity, the
/// swing time and the stance limited by the legs' room. On open ground the stance can
/// shorten past half a cycle to allow suspension.
GaitParams gaitParams(const Rig& rig, double speedMps, const GaitOptions& options = {});

} // namespace prkos::crawler
