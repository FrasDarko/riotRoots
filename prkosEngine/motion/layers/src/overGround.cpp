#include "overGround.hpp"

#include "limbs.hpp"
#include "prkos/math/quaternion.hpp"

#include <algorithm>
#include <cmath>

namespace prkos::layers::detail {
namespace {
using biped::Side;
using math::Quat;
using math::Vec3;

Quat turnBetween(Vec3 from, Vec3 to) {
    const Vec3 across = math::cross(from, to);
    const double sine = math::length(across);
    return sine < 1e-9 ? Quat{} : math::axisAngle(across * (1 / sine), std::atan2(sine, math::dot(from, to)));
}

/// Where the elbow of an arm from `shoulder` to `wrist` is, bent toward `pole`.
Vec3 elbowOf(Vec3 shoulder, Vec3 wrist, double upper, double lower, Vec3 pole) {
    const Vec3 way = wrist - shoulder;
    const double far = math::length(way);
    const Vec3 along = way * (1 / far);
    const double toFoot = (upper * upper - lower * lower + far * far) / (2 * far);
    const Vec3 out = pole - along * math::dot(pole, along);
    return shoulder + along * toFoot +
           out *
               (std::sqrt(std::max(0., upper * upper - toFoot * toFoot)) / std::max(1e-9, math::length(out)));
}
} // namespace

void armsOverGround(const biped::Body& body, const std::optional<biped::GroundQuery>& ground, double nearY,
                    const Placement& at, const std::array<double, 2>& weights, NeutralPose& pose) {
    constexpr double handCm = 3.5, elbowCm = 5; // (as thick as they are)
    const double unit = body.unitsPerCm();
    const auto groundUnder = [&](double x) { return ground ? (*ground)(x, nearY).value_or(nearY) : nearY; };
    const Quat frame = frameOf(at);
    for (const Side side : biped::sides) {
        const double weight = weights[biped::index(side)];
        const std::array arm{biped::sided(biped::UpperarmR, side), biped::sided(biped::ForearmR, side),
                             biped::sided(biped::HandR, side)};
        if (weight <= 0) {
            continue;
        }
        const biped::Solved her = placed(body, pose, at);
        const rig::BoneState &upper = her.bones[arm[0]], &lower = her.bones[arm[1]],
                             &hand = her.bones[arm[2]];
        const double inGround =
            std::max(hand.end.y - groundUnder(hand.end.x), hand.start.y - groundUnder(hand.start.x)) +
            handCm * unit;
        const double elbowDeep = lower.start.y - groundUnder(lower.start.x) + elbowCm * unit;
        if (inGround > 0 || elbowDeep > 0) {
            const double a = math::length(upper.end - upper.start), b = math::length(lower.end - lower.start);
            Vec3 wrist = hand.start;
            wrist.y -= std::max(0., inGround) * weight;
            const Vec3 way = wrist - upper.start;
            const double far = math::length(way);
            wrist = upper.start + way * (std::clamp(far, std::abs(a - b) + .05 * a, (a + b) * (1 - 1e-6)) /
                                         std::max(1e-9, far));
            // (a straight arm bends away from the body)
            const Vec3 line = math::normalized(hand.start - upper.start), bent = upper.end - upper.start;
            const Vec3 outside =
                math::rotate(her.bones[biped::Spine3].rotation, Vec3{0, 0, side == Side::Right ? 1. : -1.});
            const Vec3 pole = (bent - line * math::dot(bent, line)) * (1 / a) + outside * .1;
            double low = 0, high = 0;
            const auto elbowAt = [&](double up) {
                return elbowOf(upper.start, wrist, a, b, pole - Vec3{0, up, 0});
            };
            const auto deep = [&](double up) {
                const Vec3 elbow = elbowAt(up);
                return elbow.y - groundUnder(elbow.x) + elbowCm * unit * weight > 0;
            };
            if (deep(0)) {
                constexpr double most = 8;
                high = most;
                for (int i = 0; i < 12; ++i) {
                    const double middle = (low + high) / 2;
                    (deep(middle) ? low : high) = middle;
                }
            }
            const Vec3 elbow = elbowAt(high * weight);
            const auto own = [&](Quat world) { return math::normalized(math::conjugate(frame) * world); };
            const Quat first = turnBetween(math::normalized(upper.end - upper.start),
                                           math::normalized(elbow - upper.start)) *
                               upper.rotation;
            const Quat second =
                turnBetween(math::normalized(lower.end - lower.start), math::normalized(wrist - elbow)) *
                lower.rotation;
            Turned turned(body, pose.local);
            turned.set(arm[0], own(first));
            turned.set(arm[1], own(second));
            turned.set(arm[2], own(hand.rotation));
            pose.local = turned.local;
        }
        const int held = body.heldIndex(side);
        if (held < 0) {
            continue;
        }
        const biped::Solved now = placed(body, pose, at);
        const rig::AttachmentSpec& bat = *body.held(side);
        const rig::AttachmentState& is = now.attachments[std::size_t(held)];
        const double length = (bat.lengthCm - bat.gripAtCm) * unit, thick = bat.profile.back().y * unit;
        const double down = std::max(-1., (groundUnder(is.end.x) - thick - is.grip.y) / length);
        if (is.direction.y > down) { // (what it goes along the ground it keeps, the rest goes aside)
            const double most = std::sqrt(1 - down * down), x = std::clamp(is.direction.x, -most, most);
            const Vec3 to{x, down,
                          std::copysign(std::sqrt(std::max(0., most * most - x * x)), is.direction.z)};
            const Quat turn = math::slerp(Quat{}, turnBetween(is.direction, to), weight);
            pose.held[std::size_t(held)] =
                math::rotate(math::conjugate(now.bones[arm[2]].rotation), math::rotate(turn, is.direction));
        }
    }
}

} // namespace prkos::layers::detail
