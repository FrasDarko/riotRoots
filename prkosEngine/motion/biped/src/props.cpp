#include "propClear.hpp"

#include "prkos/math/quaternion.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace prkos::biped {

using math::Quat;
using math::Vec3;

double detail::propClear(const Body& body, const Tuning& tuning, const Solved& r, Pose& pose,
                         std::optional<GroundQuery> ground, double yNear, int attachment, WristAngles& kept,
                         double dtSeconds, std::optional<PenetrationQuery> penetration, bool withHand) {
    const double unitsPerCm = body.unitsPerCm();
    const rig::Attachment& held = body.skeleton().attachments()[static_cast<std::size_t>(attachment)];
    const rig::AttachmentSpec& pr = held.spec;
    const int hand = held.bone;
    const rig::Bone& hb = body.bone(static_cast<Bone>(hand));
    const rig::Bone& fb = body.skeleton().bone(hb.parent);
    const Quat upperarm = r.bones[static_cast<std::size_t>(fb.parent)].rotation;
    const Vec3 handStart = r.bones[static_cast<std::size_t>(hand)].start;
    const Vec3 h0 = pose.joints[static_cast<std::size_t>(hand)];
    const Vec3 f0 = pose.joints[static_cast<std::size_t>(fb.index)];
    const double startRadius = pr.profile.front().y;
    const double endRadius = pr.profile.back().y;
    const double fist = body.spec().radii.hand[1];
    const std::optional<Vec3>& direction = pose.attachmentDirection[static_cast<std::size_t>(attachment)];
    // How deep a sphere is: in the obstacle given, or below the ground.
    const auto penAt = [&](Vec3 c, double radiusCm) {
        if (penetration) {
            return (*penetration)(c, radiusCm);
        }
        const std::optional<double> gy = ground ? (*ground)(c.x, yNear) : std::optional<double>(yNear);
        return gy ? c.y + radiusCm * unitsPerCm - *gy : -std::numeric_limits<double>::infinity();
    };
    // The prop's depth with the wrist and the forearm changed by (f, d, w).
    const auto penOf = [&](double f, double d, double w) {
        const Quat rf = upperarm * rig::clampQuat(fb, rig::paramsToQuat(fb, {f0.x, f0.y, f0.z + w}));
        const Quat rh = rf * rig::clampQuat(hb, rig::paramsToQuat(hb, {h0.x + f, h0.y + d, h0.z}));
        const Vec3 grip = math::madd(handStart, math::rotate(rh, pr.grip), unitsPerCm);
        const Vec3 dr = math::normalized(math::rotate(rh, direction ? *direction : pr.direction));
        const Vec3 a = math::madd(grip, dr, -pr.gripAtCm * unitsPerCm);
        const Vec3 b = math::madd(a, dr, pr.lengthCm * unitsPerCm);
        const Vec3 m = math::lerp(a, b, 0.5);
        double pen = -std::numeric_limits<double>::infinity();
        // An obstacle of its own (a wall, the head) is sampled finer: the head fits between the ends and the
        // middle.
        if (penetration) {
            const std::array<std::pair<Vec3, double>, 5> points{{{a, startRadius},
                                                                 {math::lerp(a, b, 0.25), 3},
                                                                 {m, 3},
                                                                 {math::lerp(a, b, 0.75), 3},
                                                                 {b, endRadius}}};
            for (const auto& [c, radius] : points) {
                pen = std::max(pen, penAt(c, radius));
            }
        } else {
            const std::array<std::pair<Vec3, double>, 3> points{{{a, startRadius}, {m, 3}, {b, endRadius}}};
            for (const auto& [c, radius] : points) {
                pen = std::max(pen, penAt(c, radius));
            }
        }
        if (withHand) {
            pen = std::max(pen, penAt(math::madd(handStart, math::rotate(rh, hb.to), unitsPerCm), fist));
        }
        return pen;
    };

    WristAngles want{};
    if (penOf(0, 0, 0) > 0) {
        // Candidates around the last change, nearest first: the first that clears, else the least deep.
        std::optional<double> bestKey;
        for (const double df : {0, -15, 15, -30, 30, -50, 50, -80, 80, -110, 110}) {
            for (const double dd : {0, -25, 25}) {
                for (const double dw : {0, -30, 30, -60, 60, -90, 90}) {
                    const double f = kept.f + df;
                    const double d = kept.d + dd;
                    const double w = kept.w + dw;
                    const double pen = penOf(f, d, w);
                    const double cost = (std::abs(f) + std::abs(d) + std::abs(w)) * 0.3 + std::abs(df) +
                                        std::abs(dd) + std::abs(dw);
                    const double key = pen <= 0 ? cost : 1e4 + pen;
                    if (!bestKey || key < *bestKey) {
                        bestKey = key;
                        want = {f, d, w};
                    }
                }
            }
        }
    }
    // Turning at most propRate; back toward no change when the ground lets it.
    const double limit = tuning.propRate * std::max(dtSeconds, 1.0 / 240);
    kept.f += std::max(-limit, std::min(limit, want.f - kept.f));
    kept.d += std::max(-limit, std::min(limit, want.d - kept.d));
    kept.w += std::max(-limit, std::min(limit, want.w - kept.w));
    if (kept.f != 0 || kept.d != 0) {
        pose.joints[static_cast<std::size_t>(hand)] = {h0.x + kept.f, h0.y + kept.d, h0.z};
    }
    if (kept.w != 0) {
        pose.joints[static_cast<std::size_t>(fb.index)] = {f0.x, f0.y, f0.z + kept.w};
    }
    return penOf(kept.f, kept.d, kept.w);
}

double propFree(const Body& body, const Tuning& tuning, Pose& pose, int attachment, WristAngles& kept,
                double dtSeconds, PenetrationQuery penetration, const SolveOptions& options) {
    const Solved r = solve(body, pose, options);
    return detail::propClear(body, tuning, r, pose, std::nullopt, 0, attachment, kept, dtSeconds, penetration,
                             true);
}

} // namespace prkos::biped
