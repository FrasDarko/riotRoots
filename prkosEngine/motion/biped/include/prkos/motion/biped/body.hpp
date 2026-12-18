/// @file
/// @brief A two-legged body: its bones, its measured description and the things its hands hold.
/// @details `BodySpec` is the description — bone lengths, masses, joint ranges, the shoulder rhythm, the
/// fingers and the body's shape as cross-sections — and `Body` is that description built into a
/// `rig::Skeleton`. `defaultBodySpec()` is the measured one: a woman of 175 cm and 65 kg with a bat in
/// her right hand (sources in the README). A different character changes numbers, not code; the shape
/// sections are also what the procedural figure mesh is generated from.
///
/// Every biped has the same 22 bones in the same order, so code names them with the `Bone` enum rather
/// than by string. The right side comes first; `sided(ThighR, side)` gives either leg.
///
/// @code
///   using namespace prkos::biped;
///   Body body(defaultBodySpec());
///   const prkos::rig::Bone& shin = body.bone(sided(ShankR, Side::Left));
///   Body twoHanded(hold(body.spec(), "bottle", Side::Left));      // now carrying a bottle as well
///   if (const prkos::rig::AttachmentSpec* item = twoHanded.held(Side::Left)) { /* item->massKg */ }
/// @endcode
#pragma once
#include "prkos/math/vector.hpp"
#include "prkos/motion/rig/skeleton.hpp"

#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace prkos::biped {

/// @brief The bones of a biped, in skeleton order. Usable as an index into poses and solved poses.
enum Bone : int {
    Pelvis,
    Spine1,
    Spine2,
    Spine3,
    Neck,
    Head,
    ClavicleR,
    UpperarmR,
    ForearmR,
    HandR,
    ThighR,
    ShankR,
    FootR,
    ToesR,
    ClavicleL,
    UpperarmL,
    ForearmL,
    HandL,
    ThighL,
    ShankL,
    FootL,
    ToesL
};
inline constexpr int boneCount = 22;

/// @brief The named points of a biped, in skeleton order.
enum Point : int { HeelR, BallR, TipR, HeadCentre, HeelL, BallL, TipL };
inline constexpr int pointCount = 7;

enum class Side { Right = 0, Left = 1 };
inline constexpr std::array<Side, 2> sides{Side::Right, Side::Left};
constexpr Side other(Side s) {
    return s == Side::Right ? Side::Left : Side::Right;
}
/// @brief Index of a side in two-element arrays: 0 right, 1 left.
constexpr std::size_t index(Side s) {
    return static_cast<std::size_t>(s);
}
/// @brief The bone of the given side, named by its right-side enumerator: `sided(ThighR, Side::Left)`.
constexpr Bone sided(Bone rightBone, Side s) {
    return s == Side::Left ? static_cast<Bone>(rightBone + (ClavicleL - ClavicleR)) : rightBone;
}
/// @brief The point of the given side, named by its right-side enumerator: `sided(HeelR, Side::Left)`.
constexpr Point sided(Point rightPoint, Side s) {
    return s == Side::Left ? static_cast<Point>(rightPoint + (HeelL - HeelR)) : rightPoint;
}
/// @brief Mirror a vector of the right side's frame to the left (z changes sign).
constexpr math::Vec3 mirrored(math::Vec3 v, Side s) {
    return s == Side::Left ? math::Vec3{v.x, v.y, -v.z} : v;
}

/// @brief The clavicle follows the arm: between `startDeg` and `endDeg` of the arm's elevation in the
/// chest frame it elevates and retracts by up to the given angles (Ludewig et al. 2009).
struct ShoulderRhythm {
    double startDeg = 30;
    double endDeg = 170;
    double elevationDeg = 18;
    double retractionDeg = 16;
};

/// @brief The fingers of an empty hand, as one finger of three phalanges beyond the knuckles.
struct Fingers {
    std::array<double, 3> lengthCm{4.5, 2.6, 2.1};
    std::array<double, 3> restDeg{25, 40, 15};          ///< Resting flexion of each joint.
    std::array<double, 3> halfBreadthCm{3.9, 3.5, 3.2}; ///< Across the four fingers.
    std::array<double, 3> halfThicknessCm{1.1, 0.95, 0.8};
};

/// @brief A cross-section of the body in a bone's frame (cm). For the torso and head it is horizontal:
/// centre (x, y), half width along z, half depth along x. For the foot and toes it is vertical, across
/// the foot at x: centre y, half width along z, half height along y.
struct Section {
    Bone bone = Pelvis; ///< Midline bone, or the right-side bone (the left is mirrored).
    double x = 0;
    double y = 0;
    double halfWidth = 0;
    double halfDepth = 0;
};

/// @brief A ring around a limb bone (cm): at fraction `t` of the bone (0 at its joint, 1 at its end;
/// beyond 1 past the end), half depth along x, half width along z, and the ring's centre off the bone.
struct LimbRing {
    double t = 0;
    double halfDepth = 0;
    double halfWidth = 0;
    double centreX = 0;
    double centreZ = 0;
};

/// @brief Rings of the limbs, right side.
struct LimbShapes {
    std::vector<LimbRing> upperarm;
    std::vector<LimbRing> forearm;
    std::vector<LimbRing> hand;
    std::vector<LimbRing> thigh;
    std::vector<LimbRing> shank;
};

/// @brief Round limb radii (cm) at each bone's start and end, where rings are too much detail.
struct LimbRadii {
    std::array<double, 2> neck{};
    std::array<double, 2> upperarm{};
    std::array<double, 2> forearm{};
    std::array<double, 2> hand{};
    std::array<double, 2> thigh{};
    std::array<double, 2> shank{};
};

/// @brief A crest of hair along the scalp's midline: an elliptical arc in the head's frame (cm, degrees).
struct Crest {
    math::Vec2 centre;
    math::Vec2 axes;
    double fromDeg = 0;
    double toDeg = 0;
    int spikes = 0;
    std::array<double, 2> heightCm{}; ///< At the ends, at the top.
    double halfWidthCm = 0;
};

/// @brief A biped as described. Plain data; edit it and build a `Body`.
struct BodySpec {
    double statureCm = 0;
    double massKg = 0;
    /// The 22 bones (midline and right side), the points and what the hands hold.
    rig::SkeletonSpec skeleton;
    std::optional<ShoulderRhythm> rhythm;
    Fingers fingers;
    std::vector<Section> torso;
    std::vector<Section> head;
    std::vector<Section> foot;
    std::vector<Section> toes;
    std::array<math::Vec3, 2> eyes{}; ///< In the head's frame: right, left.
    LimbShapes limbs;
    LimbRadii radii;
    std::optional<Crest> crest;
    double soleCm = 0; ///< Thickness of the shoes' sole.
};

/// @brief The measured body: a woman of 175 cm and 65 kg, a bat in her right hand, her left hand empty.
BodySpec defaultBodySpec();

/// @brief A thing a hand can hold, described as held in the right hand.
/// @return Null when no item has this name. Known: "bat", "bottle".
const rig::AttachmentSpec* item(std::string_view name);
/// @brief The names of all known items.
std::vector<std::string> itemNames();
/// @brief The description with the named item in the given hand; whatever that hand held is let go.
/// @throws std::runtime_error when no item has this name.
BodySpec hold(const BodySpec& spec, std::string_view itemName, Side hand);
/// @brief The description with the given hand empty.
BodySpec release(const BodySpec& spec, Side hand);

/// @brief An empty hand's fingertip in the hand's frame (cm) with its fingers at `curl` of their resting
/// bend: 1 at rest, 0 flat. The palm faces -z on the right hand, +z on the left.
math::Vec3 fingerTip(const BodySpec& spec, Side side, double curl);

/// @brief A built biped: the description and its skeleton. Immutable; build another when the
/// description changes.
class Body {
public:
    /// @throws std::runtime_error when the description does not have the 22 bones of a biped.
    explicit Body(BodySpec spec);

    const BodySpec& spec() const {
        return spec_;
    }
    const rig::Skeleton& skeleton() const {
        return skeleton_;
    }
    const rig::Bone& bone(Bone b) const {
        return skeleton_.bone(b);
    }
    /// @brief World length of a model centimetre.
    double unitsPerCm() const {
        return skeleton_.unitsPerCm();
    }

    /// @return What the hand holds, or null for an empty hand.
    const rig::AttachmentSpec* held(Side hand) const;
    /// @return The index of what the hand holds in the skeleton's attachments, or -1.
    int heldIndex(Side hand) const {
        return held_[index(hand)];
    }
    /// @return The index of the named attachment (`"bat"`), or -1 when the body does not hold it.
    int attachment(std::string_view name) const {
        return skeleton_.findAttachment(name);
    }

private:
    BodySpec spec_;
    rig::Skeleton skeleton_;
    std::array<int, 2> held_{-1, -1};
};

} // namespace prkos::biped
