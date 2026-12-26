#include "workbench/arcHandles.hpp"

#include <cmath>
#include <numbers>

namespace puppetworks {
using prkos::layers::ArcAngles;
using prkos::math::Vec2;
using prkos::math::Vec3;

ArcHandles::Arm ArcHandles::at(double seconds) const {
    const ArcAngles angles = prkos::layers::arcAt(arc, seconds);
    Arm arm{keys[0][0]};
    const std::array<double, 3> ways{angles.upperArm, angles.forearm, angles.bat};
    for (std::size_t i = 0; i < ways.size(); ++i) {
        const Vec2 way = prkos::layers::directionOf(ways[i], side);
        arm[i + 1] = arm[i] + Vec3{way.x, way.y, 0} * lengthsM[i];
    }
    return arm;
}

ArcHandles arcHandles(const prkos::biped::Body& body, const prkos::layers::Animation& animation,
                      prkos::layers::Aim aim, int side, Vec2 boxM) {
    const prkos::layers::ReachRules& reach = animation.strike.reach;
    const auto& bat = *body.held(prkos::biped::Side::Right);
    ArcHandles out;
    out.aim = aim;
    out.side = side;
    out.arc = animation.arcs[aim];
    out.lengthsM = {length(body.bone(prkos::biped::UpperarmR).to) / 100,
                    (length(body.bone(prkos::biped::ForearmR).to) + prkos::layers::handCm) / 100,
                    (bat.lengthCm - bat.gripAtCm) / 100};
    out.keys[0][0] = {boxM.x, boxM.y - reach.hubUpCm / 100, -side * reach.hubSideCm / 100};
    for (std::size_t k = 0; k < out.keys.size(); ++k) {
        out.keys[k] = out.at(out.arc[k].ms / 1000);
    }
    constexpr double step = .001;
    const double from = out.arc.front().ms / 1000, to = out.arc.back().ms / 1000;
    for (double t = from; t < to + step / 2; t += step) {
        const ArcHandles::Arm arm = out.at(t);
        out.hand.push_back(arm[2]);
        out.tip.push_back(arm[3]);
    }
    return out;
}

Vec3 placeOf(const ArcHandles& arc, ArcHandle handle) {
    return arc.keys[handle.key][std::size_t(handle.part) + 1];
}

void dragHandle(prkos::layers::Animation& animation, const ArcHandles& arc, ArcHandle handle, Vec2 toM) {
    const Vec3 from = arc.keys[handle.key][std::size_t(handle.part)];
    const double x = (toM.x - from.x) * arc.side, up = from.y - toM.y;
    if (std::hypot(x, up) < .01) {
        return;
    }
    ArcAngles& angles = animation.arcs[arc.aim][handle.key].angles;
    double& angle = handle.part == ArcPart::UpperArm  ? angles.upperArm
                    : handle.part == ArcPart::Forearm ? angles.forearm
                                                      : angles.bat;
    const double wanted = std::atan2(up, x) * 180 / std::numbers::pi;
    angle = std::round(angle + std::remainder(wanted - angle, 360.));
}
} // namespace puppetworks
