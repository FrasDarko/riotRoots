// A pose's bones turned one by one in the neutral frame, and how a hand holds the bat (private to
// prkos::layers): what a shape and a reach are both made with.
#pragma once
#include "prkos/math/quaternion.hpp"
#include "prkos/motion/biped/body.hpp"
#include "prkos/motion/rig/pose.hpp"
#include "prkos/motion/rig/skeleton.hpp"

namespace prkos::layers::detail {

/// Each bone's rotation in the neutral frame, from its parent on.
class Turned {
public:
    explicit Turned(const biped::Body& body, const rig::Rotations& pose = {});
    /// The bone as it is to be in the frame. Its children keep their joints, not their directions.
    void set(int bone, math::Quat world);
    void setLocal(int bone, math::Quat own);
    math::Quat operator[](int bone) const {
        return world_[std::size_t(bone)];
    }
    const biped::Body& body() const {
        return *body_;
    }
    rig::Rotations local{};

private:
    const biped::Body* body_;
    rig::Rotations world_{};
};

/// A limb bone's frame: its -y along `way`, its hinge (z) as near `hinge` as that allows.
math::Quat boneAlong(math::Vec3 way, math::Vec3 hinge);

/// The shoulder goes up and back with the arm, as `biped::solve` has it. `arm`: the way of the upper arm.
math::Quat clavicleFor(const biped::Body& body, biped::Side side, math::Quat chest, math::Vec3 arm);

/// A direction in the plane of play, turned out of it by `spread` toward the side's outside.
math::Vec3 along(double deg, double spreadDeg, biped::Side side);

/// The whole arm along two ways, from the shoulder girdle on; an empty hand hangs easily.
/// @param loose The elbow's hinge while the arm is straight.
void armAlong(Turned& out, biped::Side side, math::Vec3 upper, math::Vec3 lower, math::Vec3 loose);

/// The forearm turned about itself until the bat lies in the plane the wrist bends it in, the wrist as far
/// as it goes toward it, and the rest in the fingers. `out` has the forearm with its hinge at the elbow.
/// @return The way the bat points in the hand's frame.
math::Vec3 hold(Turned& out, math::Vec3 bat);

} // namespace prkos::layers::detail
