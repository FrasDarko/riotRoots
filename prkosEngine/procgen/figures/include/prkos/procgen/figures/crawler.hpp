/// @file
/// @brief The Crawler as the animation prototype draws it, generated as a skinned 3D model.
/// @details Clockwork of patinated bronze, worn steel and brass, simple shapes, no textures: a glowing blue
/// energy core in a dark socket between a heavy bronze block (the big eye at its end, the rider's cradle
/// on top) and a smaller steel one (a small lamp, an exhaust); big gears on the near faces and behind the
/// core, two turning rings of energy and a hot heart inside the core; four sprawled legs - a brass hip
/// housing, the bronze femur, the brass knee hub with its steel axle caps, the steel shank in a bronze
/// sleeve, the brass ankle and three steel claws.
///
/// The model obeys the skin contract (`prkos/character/README.md`): glTF axes and metres, modelled in the
/// rig's neutral stance with the claws' tips on Y = 0, the body's centre above the origin, its +x end
/// toward +Z and its near side (the right, model +z of the crawler) toward -X. The legs' lengths, the
/// body's size and the cradle come from the `crawler::Rig`; the look - the case, the core, the gears, the
/// eyes and the colours - from `CrawlerLook`, in centimetres at size 1 and scaled by the rig's size.
///
/// **Joints** (what `character::CrawlerSkin` drives):
///
/// | Joint | What it carries |
/// | --- | --- |
/// | `body` | the case, the core's glass and socket, the eyes and their collars, the cradle, the exhaust |
/// | `hip_LF` ... | per leg (`LF`, `RF`, `LH`, `RH`): the hip housing, turning about the body's up |
/// | `femur_LF` ... | the femur, the knee hub and its axle caps |
/// | `tibia_LF` ... | the shank and its sleeve |
/// | `foot_LF` ... | the ankle, laid along the surface it stands on |
/// | `clawFore_LF`, `clawAft_LF`, `clawMid_LF` ... | the claws, spread on the surface or curled in |
/// | the gears' ids (`gearFront` ...) | a gear, turning about its axle (`crawlerSpinners`) |
/// | `ring1`, `ring2` | the energy rings in the core, turning about its up |
/// | `heart` | the core's hot heart, swelling with its glow |
/// | `lidFront`, `lidRear` | the dark lid over each eye, turned away as that eye lights up |
///
/// Pure and deterministic. A few milliseconds; make it once, when the Crawler loads.
///
/// @code
///   using namespace prkos;
///   const crawler::Rig rig = crawler::build({});
///   auto model = std::make_shared<const model::Model>(figures::crawlerModel(rig));
///   character::CrawlerSkin skin(model, rig);
///   character::SkinPose placed;
///   skin.pose(crawler::step(rig, state, input), placed);      // every frame
/// @endcode
#pragma once
#include "prkos/math/vector.hpp"
#include "prkos/model/model.hpp"
#include "prkos/motion/crawler/rig.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace prkos::figures {

/// @brief A block of the case: a side profile in the body's x-y plane (cm; its convex hull is used),
/// extruded over the depth from -halfDepthCm to halfDepthCm.
struct CaseBlock {
    std::vector<math::Vec2> profile;
    double halfDepthCm = 0;
};

/// @brief A ball: a centre in the crawler's model frame (cm: X to its +x end, Y up, Z to the near side) and
/// a radius.
struct Ball {
    math::Vec3 centreCm;
    double radiusCm = 0;
};

/// @brief A spur gear of the clockwork. Gears of one module mesh.
struct Gear {
    std::string id;           ///< Also its joint's name.
    math::Vec3 centreCm{};    ///< Its axle, for a gear the clock drives (its plane is at this z).
    std::string meshesWith{}; ///< Or the gear (listed before it) it meshes with...
    double atDeg = 0;         ///< ... set this far round that one's centre.
    double moduleCm = 2;      ///< Pitch diameter over teeth.
    int teeth = 12;
    int spokes = 0; ///< 0: a plate with five holes.
    std::uint32_t colour = 0xc4a14c;
    double drive = 1;    ///< Turns per turn of the main gear, for a gear the clock drives.
    double phaseRad = 0; ///< Its angle at the clock's zero.
};

/// @brief A ring of energy turning in the core: radius (share of the core's), tilt, turns per second and
/// per gait cycle, angle at zero.
struct EnergyRing {
    double radiusShare = 0;
    double tiltDeg = 0;
    double turnsPerSecond = 0;
    double turnsPerCycle = 0;
    double phaseRad = 0;
};

/// @brief How the core's heart glows: a slow pulse and more as the gait runs faster.
struct CoreGlow {
    double pulseHz = 0.55;
    double pulseDepth = 0.07;        ///< The pulse's share of the glow.
    double run = 0.3;                ///< How much more it glows at speed...
    double runCyclesPerSecond = 2.5; ///< ... reached at this many gait cycles a second.
};

/// @brief The Crawler's look as the prototype draws it (its `PALETTE` and `LOOK`): colours sRGB 0xRRGGBB,
/// lengths in centimetres at size 1.
struct CrawlerLook {
    std::uint32_t patina = 0x6b7759;
    std::uint32_t bronze = 0x9a6a3a;
    std::uint32_t brass = 0xc4a14c;
    std::uint32_t steel = 0x8b9094;
    std::uint32_t steelDark = 0x4e5459;
    std::uint32_t iron = 0x25221e;
    std::uint32_t core = 0x38a6ff;
    std::uint32_t coreHot = 0xe4f7ff;
    std::uint32_t coreDeep = 0x0b3a8a;
    std::uint32_t lampOff = 0x2c3a44;
    std::uint32_t lampOn = 0x8fd8ff;

    Ball coreBall{{-3, 1, 0}, 15}; ///< The energy core, between the blocks.
    /// The heavy block at the +x end (its near face patina, the rest bronze).
    CaseBlock front{{{5, -4}, {9, -11}, {30, -11}, {37, -4}, {36, 3}, {28, 10}, {10, 10}}, 15};
    /// The smaller block at the other end (its near face steel, the rest dark steel).
    CaseBlock rear{{{-16, -8}, {-31, -9}, {-37, -3}, {-36, 4}, {-29, 8}, {-17, 6}}, 14};
    math::Vec3 exhaustFromCm{-34, 4, -5}; ///< The exhaust out of the rear block, up and back.
    math::Vec3 exhaustToCm{-41, 14, -5};
    double exhaustRadiusCm = 2.4;
    std::vector<Gear> gears{{"gearCrown", {-9, 4, -16}, "", 0, 2, 14, 5, 0xc4a14c, -0.7, 0},
                            {"gearCrown2", {}, "gearCrown", 14, 2, 8, 0, 0x8b9094, 0, 0},
                            {"gearFront", {20, -0.4, 16.5}, "", 0, 1.8, 12, 4, 0x8b9094, 1, 0},
                            {"gearRear", {-24, 0.4, 16}, "", 0, 1.8, 10, 3, 0x9a6a3a, -1.2, 0.3},
                            {"gearPinion", {}, "gearRear", 75, 1.8, 8, 0, 0xc4a14c, 0, 0}};
    double gearThicknessCm = 2.2;
    Ball eyeFront{{37.5, -0.5, 7}, 4.2}; ///< The big lens at the +x end.
    Ball eyeRear{{-37.2, 1.5, 6}, 2.6};  ///< The small lamp at the other.
    std::vector<EnergyRing> rings{{0.74, 62, 0.21, 0.45, 0}, {0.56, -48, -0.33, -0.7, 2}};
    double heartShare = 0.42; ///< The heart's radius, of the core's.
    CoreGlow glow;
};

/// @brief The Crawler: a skinned model of the rig in its neutral stance (see the file comment).
/// @details About 10 000 triangles and 39 joints with the default look.
model::Model crawlerModel(const crawler::Rig& rig, const CrawlerLook& look = {});

/// @brief A joint of the generated Crawler that turns about its own pivot as the clock runs.
struct Spinner {
    std::string joint;
    math::Vec3 axis;          ///< Unit, in the model's axes (glTF).
    double turnsPerCycle = 0; ///< Per gait cycle of the clock (`crawler::Pose::gearTurns`).
    double turnsPerSecond = 0;
};

/// @brief The gears and the energy rings of the model `crawlerModel` makes for this rig and look, and how
/// they turn: the main gears half a turn a gait cycle (`crawler::BodyTuning::gearTurnsPerCycle`) times their
/// drive, a meshing gear the other way by the ratio of their teeth, the rings by their own rates.
std::vector<Spinner> crawlerSpinners(const crawler::Rig& rig, const CrawlerLook& look = {});

} // namespace prkos::figures
