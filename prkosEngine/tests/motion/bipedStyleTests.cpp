// engine.biped.style: prkos::biped's style layer frame after frame, its springs carried - three levels, a
// rest pose to measure from, a root that accelerates both ways (the hair), a bat that needs clearing, frames
// of dt 0 and a long one - against values recorded from the animation prototype
// (.local/player-port/traces/bipedStyle.js); then the prototype's own rules for the layer.
#include "bipedReference.hpp"
#include "prkos/motion/biped/style.hpp"
#include "prkos/motion/biped/tuning.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <string>

using namespace prkos;
using bipedReference::Json;
using bipedReference::number;
using bipedReference::vec3;

namespace {

/// The joints the trace records, in `Bone` order.
constexpr std::array<biped::Bone, 13> recorded{
    biped::Spine1,    biped::Spine2,    biped::Spine3,   biped::Neck,  biped::Head,
    biped::ClavicleR, biped::UpperarmR, biped::ForearmR, biped::HandR, biped::ClavicleL,
    biped::UpperarmL, biped::ForearmL,  biped::HandL};

} // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: biped_style_tests <biped-style-reference.json>\n");
        return 2;
    }
    reference::Check check(argv[1], 1e-11);
    const bipedReference::Bodies bodies;
    const biped::Tuning tuning;
    const biped::StyleTuning style;
    for (const Json& seq : check.doc()["sequences"]) {
        const biped::Body& body = bodies.get(seq["body"]);
        biped::StyleOptions options;
        if (!seq["base"].is_null()) {
            std::array<rig::JointParams, rig::maxBones> base{};
            for (std::size_t i = 0; i < seq["base"].size(); ++i) {
                if (!seq["base"][i].is_null()) {
                    base[i] = vec3(seq["base"][i]);
                }
            }
            options.base = base;
        }
        if (!seq["cheat"].is_null()) {
            options.cheat =
                biped::Cheat{number(seq["cheat"][0]), number(seq["cheat"][1]), number(seq["cheat"][2])};
        }
        biped::StyleState state;
        biped::Pose pose;
        int frame = 0;
        for (const Json& f : seq["frames"]) {
            const std::string at = seq["name"].get<std::string>() + " frame " + std::to_string(frame++);
            if (!f["pose"].is_null()) {
                pose = biped::Pose{};
                for (std::size_t i = 0; i < f["pose"].size(); ++i) {
                    if (!f["pose"][i].is_null()) {
                        pose.joints[i] = vec3(f["pose"][i]);
                    }
                }
            }
            pose.root = vec3(f["root"]);
            pose.yawDeg = number(f["yaw"]);
            options.level = f["level"].is_null() ? std::nullopt : std::optional(number(f["level"]));
            const biped::Pose out =
                biped::applyStyle(body, tuning, style, state, pose, number(f["dt"]), options);
            for (std::size_t k = 0; k < recorded.size(); ++k) {
                const auto i = static_cast<std::size_t>(recorded[k]);
                const auto& bone = body.bone(recorded[k]);
                const auto expected = vec3(f["out"][k]);
                if (std::hypot(expected.x, expected.y) >= 180 || std::abs(expected.z) >= 180) {
                    // Keep the entire spring overshoot, but the drawn arm must
                    // stop on this side of the joint instead of wrapping around.
                    check.near(*state.position[i], f["out"][k], at + " spring " + bone.id);
                    check.require(math::length(out.joints[i] - rig::clampParams(bone, expected)) < 1e-11,
                                  at + " displayed limit " + bone.id);
                } else {
                    check.near(out.joints[i], f["out"][k], at + " " + bone.id);
                }
            }
            check.near(out.hairBend, f["hairBend"], at + " hair bend");
            const Json& st = f["state"];
            check.near(state.hair, st["hair"], at + " hair");
            check.near(state.hairV, st["hairV"], at + " hair rate");
            check.require(state.rootX.has_value() == !st["rx"].is_null(), at + " root kept");
            check.require(state.rootSpeed.has_value() == !st["rvel"].is_null(), at + " speed kept");
            if (state.rootSpeed && !st["rvel"].is_null()) {
                check.near(*state.rootSpeed, st["rvel"], at + " root speed");
            }
            check.near(*state.position[biped::Spine1], st["spine1"], at + " spine position");
            check.near(*state.position[biped::HandR], st["hand"], at + " hand position");
            check.near(state.velocity[biped::HandR], st["handV"], at + " hand rate");
        }
    }

    // The prototype's own rules (style.js selfTest): follow-through grows with the level, and the hand
    // settles later than the spine.
    {
        const biped::Body& body = bodies.bat;
        const auto overshoot = [&](double level) {
            biped::StyleState state;
            double peak = -1e9;
            for (int i = 0; i < 240; ++i) {
                biped::Pose pose;
                pose.joints = biped::namedPose("stand");
                pose.joints[biped::UpperarmR] = {i < 10 ? 0.0 : 40.0, 8, 0};
                const biped::Pose out =
                    biped::applyStyle(body, tuning, style, state, pose, 1.0 / 120, {.level = level});
                peak = std::max(peak, out.joints[biped::UpperarmR].x);
            }
            return peak / (40 * (1 + style.exaggerate * level)) - 1;
        };
        const double o0 = overshoot(0);
        const double o5 = overshoot(0.5);
        const double o1 = overshoot(1);
        check.require(o0 < 0.01 && o5 > 0.05 && o1 > o5, "rule: follow-through grows with the level");
        biped::StyleState state;
        double t90Spine = -1;
        double t90Hand = -1;
        for (int i = 0; i < 240; ++i) {
            biped::Pose pose;
            const double a = i < 10 ? 0 : 20;
            pose.joints[biped::Spine2] = {a, 0, 0};
            pose.joints[biped::HandR] = {a, 0, 0};
            const biped::Pose out =
                biped::applyStyle(body, tuning, style, state, pose, 1.0 / 120, {.level = 0});
            if (t90Spine < 0 && out.joints[biped::Spine2].x >= 18) {
                t90Spine = (i - 10) / 120.0;
            }
            if (t90Hand < 0 && out.joints[biped::HandR].x >= 18) {
                t90Hand = (i - 10) / 120.0;
            }
        }
        check.require(t90Spine >= 0 && t90Hand >= 0 && t90Spine < t90Hand,
                      "rule: succession (spine before hand)");
    }
    return check.finish("engine.biped.style");
}
