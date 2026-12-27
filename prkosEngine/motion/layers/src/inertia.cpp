#include "prkos/motion/layers/inertia.hpp"

#include "prkos/math/quaternion.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace prkos::layers {
namespace {
using math::Quat;
using math::Vec3;

/// How far from each joint the farthest end of what hangs on it can be, m.
std::array<double, biped::boneCount> leversOf(const biped::Body& body) {
    std::array<double, biped::boneCount> out{};
    for (int i = biped::boneCount - 1; i >= 0; --i) { // (a bone comes after its parent)
        const rig::Bone& bone = body.bone(biped::Bone(i));
        out[std::size_t(i)] += math::length(bone.to) / 100;
        if (bone.parent >= 0) {
            double& parent = out[std::size_t(bone.parent)];
            parent = std::max(parent, out[std::size_t(i)]);
        }
    }
    return out;
}

Quat facing(double yawDeg) {
    return math::rotY(yawDeg * std::numbers::pi / 180);
}
} // namespace

Vec3 Inertia::speedOf(Quat from, Quat to, double seconds) {
    return math::logMap(math::normalized(to * math::conjugate(from))) * (1 / seconds);
}

Vec3 Inertia::Part::follow(Vec3 now, double most, double settleSeconds, double seconds, bool watches) {
    const Vec3 change = now - speed;
    speed = now;
    if (const double size = math::length(change); watches && size > most) {
        offSpeed = offSpeed - change * (1 - most / size);
    }
    // (critically damped: back without swinging over)
    const double rate = 1 / std::max(settleSeconds, 1e-3), left = std::exp(-rate * seconds);
    const Vec3 drive = offSpeed + off * rate;
    off = (off + drive * seconds) * left;
    offSpeed = (offSpeed - drive * (rate * seconds)) * left;
    return off;
}

void Inertia::drawn(biped::Bone bone, Quat turn, Vec3 speed) {
    drawn_.turns[std::size_t(bone)] = turn;
    drawn_.speeds[std::size_t(bone)] = speed;
}

void Inertia::drawn(const NeutralPose& pose, double yawDeg, double seconds) {
    const Quat faces = facing(yawDeg);
    const Drawn was = drawn_;
    drawn_.hips = math::rotate(faces, pose.pelvisCm);
    for (std::size_t i = 0; i < turns_.size(); ++i) {
        drawn_.turns[i] = i == std::size_t(biped::Pelvis) ? faces * pose.local[i] : pose.local[i];
    }
    if (seen_ < 2 || seconds <= 0) {
        return;
    }
    drawn_.hipsSpeed = (drawn_.hips - was.hips) * (1 / seconds);
    for (std::size_t i = 0; i < turns_.size(); ++i) {
        drawn_.speeds[i] = speedOf(was.turns[i], drawn_.turns[i], seconds);
    }
}

void Inertia::restart() {
    for (std::size_t i = 0; i < turns_.size(); ++i) {
        turns_[i] = {.speed = drawn_.speeds[i]};
    }
    turnsWere_ = drawn_.turns;
    hips_ = {.speed = drawn_.hipsSpeed};
    hipsWere_ = drawn_.hips;
}

double Inertia::lifted(const InertiaRules& rules, double cm, double seconds, double weight, double least) {
    if (seconds <= 0) {
        return cm;
    }
    const Vec3 speed{0, (cm - liftWas_) / seconds, 0};
    liftWas_ = cm;
    const double off =
        lift_.follow(speed, rules.mostChange * 100 * seconds, rules.settleSeconds, seconds, seen_ >= 2).y;
    const double lift = cm + weight * off;
    if (lift < least) { // (it goes on from there)
        lift_.off.y = weight > 0 ? off + (least - lift) / weight : off;
        lift_.offSpeed.y = 0;
        return least;
    }
    return lift;
}

void Inertia::apply(const biped::Body& body, const InertiaRules& rules, double yawDeg, double seconds,
                    double weight, NeutralPose& pose) {
    if (seconds <= 0) {
        return;
    }
    const std::array<double, biped::boneCount> levers = leversOf(body);
    const bool watches = seen_ >= 2;
    const auto follow = [&](Part& part, Vec3 speed, double lever) {
        return part.follow(seen_ > 0 ? speed : Vec3{}, rules.mostChange * seconds / lever,
                           rules.settleSeconds, seconds, watches) *
               weight;
    };
    const Quat faces = facing(yawDeg), back = math::conjugate(faces);
    const Vec3 hips = math::rotate(faces, pose.pelvisCm);
    const Vec3 off = follow(hips_, (hips - hipsWere_) * (1 / seconds), .01);
    hipsWere_ = hips;
    pose.pelvisCm = pose.pelvisCm + math::rotate(back, off);
    constexpr double nothing = 1e-9;
    for (std::size_t i = 0; i < turns_.size(); ++i) {
        const bool pelvis = i == std::size_t(biped::Pelvis);
        const Quat is = pelvis ? faces * pose.local[i] : pose.local[i];
        const Vec3 turn = follow(turns_[i], speedOf(turnsWere_[i], is, seconds), levers[i]);
        turnsWere_[i] = is;
        if (math::length(turn) > nothing) {
            const Quat drawn = math::normalized(math::expMap(turn) * is);
            pose.local[i] = pelvis ? math::normalized(back * drawn) : drawn;
        }
    }
    seen_ = std::min(seen_ + 1, 2);
}
} // namespace prkos::layers
