#include "workbench/arcHandles.hpp"

#include <cmath>

namespace puppetworks {
using prkos::layers::ArcAngles;
using prkos::math::Vec2;
using prkos::math::Vec3;

ArcHandles::Arm ArcHandles::with(const ArcAngles& angles) const {
    const prkos::layers::ArcWays ways = prkos::layers::waysOf(arcs, aim, angles, side, batSide);
    Arm arm{keys[0][0]};
    arm[1] = arm[0] + ways.upperArm * lengthsM[0];
    arm[2] = arm[1] + ways.forearm * lengthsM[1];
    arm[3] = arm[2] + ways.bat * lengthsM[2];
    return arm;
}

ArcHandles arcHandles(const prkos::biped::Body& body, const prkos::layers::Animation& animation,
                      prkos::layers::Aim aim, int side, int batSide, Vec2 boxM) {
    const prkos::layers::ReachRules& reach = animation.strike.reach;
    const auto& bat = *body.held(prkos::biped::Side::Right);
    ArcHandles out;
    out.aim = aim;
    out.side = side;
    out.batSide = batSide;
    out.arcs = animation.arcs;
    out.lengthsM = {length(body.bone(prkos::biped::UpperarmR).to) / 100,
                    (length(body.bone(prkos::biped::ForearmR).to) + prkos::layers::handCm) / 100,
                    (bat.lengthCm - bat.gripAtCm) / 100};
    out.keys[0][0] = {boxM.x, boxM.y - reach.hubUpCm / 100, batSide * reach.hubSideCm / 100};
    const prkos::layers::BatArc& arc = out.arc();
    for (std::size_t k = 0; k < out.keys.size(); ++k) {
        out.keys[k] = out.with(arc[k].angles);
    }
    for (double ms = arc.front().ms; ms <= arc.back().ms; ++ms) {
        const ArcHandles::Arm arm = out.with(prkos::layers::arcAt(arc, ms / 1000));
        out.hand.push_back(arm[2]);
        out.tip.push_back(arm[3]);
    }
    return out;
}

Vec3 placeOf(const ArcHandles& arc, ArcHandle handle) {
    return arc.keys[handle.key][std::size_t(handle.part) + 1];
}

void dragHandle(prkos::layers::Animation& animation, const ArcHandles& arc, ArcHandle handle, Vec2 to,
                prkos::biped::FunctionRef<Vec2(Vec3)> picture) {
    double ArcAngles::* part = handle.part == ArcPart::UpperArm  ? &ArcAngles::upperArm
                               : handle.part == ArcPart::Forearm ? &ArcAngles::forearm
                                                                 : &ArcAngles::bat;
    ArcHandles moved = arc;
    ArcAngles& angles = moved.arcs[arc.aim][handle.key].angles;
    const double was = angles.*part;
    // (out of the plane two angles can be drawn at one place: the nearer to what it was)
    double least = 1e9, best = was;
    for (int turn = 0; turn <= 360; ++turn) {
        const double by = turn % 2 ? (turn + 1) / 2 : -turn / 2;
        angles.*part = std::round(was) + by;
        const Vec2 off = picture(moved.with(angles)[std::size_t(handle.part) + 1]) - to;
        if (const double far = std::hypot(off.x, off.y); far < least - 1e-6) {
            least = far;
            best = angles.*part;
        }
    }
    animation.arcs[arc.aim][handle.key].angles.*part = best;
}
} // namespace puppetworks
