// The body's surface as spheres, and how deep it is in the ground (private to prkos::biped). Ported from
// the prototype's src/actor/motion.js: bodySpheres, groundPen.
#pragma once
#include "prkos/math/quaternion.hpp"
#include "prkos/math/vector.hpp"
#include "prkos/motion/biped/body.hpp"
#include "prkos/motion/biped/functionRef.hpp"
#include "prkos/motion/biped/pose.hpp"

#include <limits>
#include <optional>

namespace prkos::biped::detail {

/// @brief What a sphere of the body's surface stands for. The prototype names them by string (`hip_R`,
/// `bat0`); `index` says which: the torso section, the side (`index(s)`) or the attachment.
enum class SphereKind {
    TorsoSection, ///< A torso section by its half depth; index: in `BodySpec::torso`.
    Head,         ///< The head's centre, 9.5 cm.
    Hip,          ///< The thigh's start; index: the side.
    Knee,         ///< The thigh's end.
    Ankle,        ///< The shank's end.
    Shoulder,     ///< The upper arm's start.
    Elbow,        ///< The upper arm's end.
    Wrist,        ///< The forearm's end.
    Hand,      ///< The hand's end: an empty hand's knuckles as thick as the open palm, a fist by its radius.
    Heel,      ///< The heel point, radius 0.
    Ball,      ///< The ball point, radius 0.
    Tip,       ///< The shoe tip point, radius 0.
    Fingertip, ///< An empty hand's fingertip, the distal phalanx's half thickness.
    AttachmentStart, ///< What a hand holds, its start; index: the attachment.
    AttachmentEnd,   ///< Its end.
};

struct BodySphere {
    math::Vec3 centre; ///< World.
    double radiusCm = 0;
    SphereKind kind = SphereKind::Head;
    int index = 0;
};

/// @brief Calls f(const BodySphere&) for each sphere of the body's surface in the prototype's order:
/// the torso sections, the head, then per side (right, left) the limbs' joints and ends, the sole points
/// and an empty hand's fingertip; with `props`, the start and end of each thing the hands hold. No
/// allocation. Prototype: `bodySpheres(rig, r, props)`.
template <typename F> void forEachBodySphere(const Body& body, const Solved& r, bool props, F&& f) {
    const BodySpec& d = body.spec();
    for (std::size_t i = 0; i < d.torso.size(); ++i) {
        const Section& s = d.torso[i];
        f(BodySphere{r.at(s.bone, {s.x, s.y, 0}), s.halfDepth, SphereKind::TorsoSection,
                     static_cast<int>(i)});
    }
    f(BodySphere{r.points[HeadCentre], 9.5, SphereKind::Head, 0});
    for (const Side s : sides) {
        const int k = static_cast<int>(index(s));
        const auto& bone = [&](Bone b) -> const rig::BoneState& { return r.bones[sided(b, s)]; };
        const std::optional<math::Vec3>& tip = r.fingertip[index(s)];
        f(BodySphere{bone(ThighR).start, d.radii.thigh[0], SphereKind::Hip, k});
        f(BodySphere{bone(ThighR).end, d.radii.thigh[1], SphereKind::Knee, k});
        f(BodySphere{bone(ShankR).end, d.radii.shank[1], SphereKind::Ankle, k});
        f(BodySphere{bone(UpperarmR).start, d.radii.upperarm[0], SphereKind::Shoulder, k});
        f(BodySphere{bone(UpperarmR).end, d.radii.upperarm[1], SphereKind::Elbow, k});
        f(BodySphere{bone(ForearmR).end, d.radii.forearm[1], SphereKind::Wrist, k});
        f(BodySphere{bone(HandR).end, tip ? d.limbs.hand[2].halfWidth : d.radii.hand[1], SphereKind::Hand,
                     k});
        f(BodySphere{r.points[sided(HeelR, s)], 0, SphereKind::Heel, k});
        f(BodySphere{r.points[sided(BallR, s)], 0, SphereKind::Ball, k});
        f(BodySphere{r.points[sided(TipR, s)], 0, SphereKind::Tip, k});
        if (tip) {
            f(BodySphere{*tip, d.fingers.halfThicknessCm[2], SphereKind::Fingertip, k});
        }
    }
    if (props) {
        const auto& attachments = body.skeleton().attachments();
        for (std::size_t i = 0; i < attachments.size(); ++i) {
            const auto& profile = attachments[i].spec.profile;
            const rig::AttachmentState& a = r.attachments[i];
            f(BodySphere{a.start, profile.front().y, SphereKind::AttachmentStart, static_cast<int>(i)});
            f(BodySphere{a.end, profile.back().y, SphereKind::AttachmentEnd, static_cast<int>(i)});
        }
    }
}

/// @brief How far the body's lowest surface point is below the ground (world units, y down; < 0: above
/// it), the ground at each sphere's x from `ground` near `yNear`, or flat at `yNear` without one; with
/// `props` what the hands hold counts too, without `arms` nothing from the elbows on does. -infinity when the
/// ground is nowhere. Prototype: `groundPen`.
inline double groundPen(const Body& body, const Solved& r, std::optional<GroundQuery> ground, double yNear,
                        bool props, bool arms = true) {
    double pen = -std::numeric_limits<double>::infinity();
    const double unitsPerCm = body.unitsPerCm();
    forEachBodySphere(body, r, props, [&](const BodySphere& s) {
        const bool ofArm = s.kind == SphereKind::Elbow || s.kind == SphereKind::Wrist ||
                           s.kind == SphereKind::Hand || s.kind == SphereKind::Fingertip;
        if (ofArm && !arms) {
            return;
        }
        const std::optional<double> g = ground ? (*ground)(s.centre.x, yNear) : std::optional<double>(yNear);
        if (g) {
            pen = std::max(pen, s.centre.y + s.radiusCm * unitsPerCm - *g);
        }
    });
    return pen;
}

} // namespace prkos::biped::detail
