// engine.biped.idle: prkos::biped's standing idle frame after frame, its state carried - rested and tired,
// the feet moved and stepping to their anchors, a stop's absorption, crouching in and out at three depths,
// a given base pose with the cheat and without the rhythm, a clock that jumps and goes back - against
// values recorded from the animation prototype (.local/player-port/traces/bipedIdle.js); then the
// prototype's own rules for a long idle.
#include "bipedReference.hpp"
#include "prkos/motion/biped/idle.hpp"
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

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: biped_idle_tests <biped-idle-reference.json>\n");
        return 2;
    }
    reference::Check check(argv[1]);
    const bipedReference::Bodies bodies;
    for (const Json& seq : check.doc()["sequences"]) {
        const biped::Body& body = bodies.get(seq["body"]);
        biped::Tuning tuning;
        tuning.crouch.depth = number(seq["depth"]);
        biped::IdleInput input;
        input.yawDeg = number(seq["yaw"]);
        input.x = number(seq["x"]);
        input.y = number(seq["y"]);
        if (!seq["exertion"].is_null()) {
            input.exertion = number(seq["exertion"]);
        }
        if (!seq["amp"].is_null()) {
            input.amp = number(seq["amp"]);
        }
        if (!seq["seed"].is_null()) {
            input.seed = number(seq["seed"]);
        }
        if (!seq["base"].is_null()) {
            std::array<rig::JointParams, rig::maxBones> base{};
            for (std::size_t i = 0; i < seq["base"].size(); ++i) {
                if (!seq["base"][i].is_null()) {
                    base[i] = vec3(seq["base"][i]);
                }
            }
            input.base = base;
        }
        const biped::SolveOptions options = bipedReference::readOptions(seq["opts"]);
        input.cheat = options.cheat;
        input.rhythm = options.rhythm;
        biped::IdleState state;
        int frame = 0;
        for (const Json& f : seq["frames"]) {
            const std::string at = seq["name"].get<std::string>() + " frame " + std::to_string(frame++);
            input.timeSeconds = number(f["t"]);
            input.crouch = number(f["crouch"]);
            for (const biped::Side s : biped::sides) {
                const std::size_t i = biped::index(s);
                input.anchors[i] =
                    f["anchors"][i].is_null() ? std::nullopt : std::optional(vec3(f["anchors"][i]));
                const Json& settle = f["settle"][i];
                input.settle[i] = settle.is_null()
                                      ? std::nullopt
                                      : std::optional(biped::IdleSettle{vec3(settle[0]), number(settle[1]),
                                                                        number(settle[2])});
            }
            input.brake = f["brake"].is_null()
                              ? std::nullopt
                              : std::optional(biped::Absorption{number(f["brake"][0]), number(f["brake"][1]),
                                                                number(f["brake"][2])});
            const biped::Pose pose = biped::idle(body, tuning, state, input);
            bipedReference::comparePose(check, body, pose, f["out"], at);
            const Json& st = f["state"];
            check.near(state.phase, st["phase"], at + " phase");
            check.require(state.lastTime.has_value(), at + " time kept");
            if (state.lastTime) {
                check.near(*state.lastTime, st["t"], at + " time");
            }
            check.near(state.heelDeg[0], st["heel"][0], at + " heel R");
            check.near(state.heelDeg[1], st["heel"][1], at + " heel L");
            check.near(state.crouchShift, st["crouchShift"], at + " crouch shift");
        }
    }

    // The prototype's own rules for the idle (motion.js selfTest): 90 s at 20 Hz, the ankles planted, the
    // soles on the ground, the centre of mass between the heels and the toes, the weight shifting.
    {
        const biped::Body& body = bodies.bat;
        const biped::Tuning tuning;
        const double unitsPerCm = body.unitsPerCm();
        biped::IdleState state;
        biped::IdleInput input;
        input.cheat = biped::Cheat{10, 20, 25};
        const biped::SolveOptions options{.cheat = input.cheat};
        std::array<math::Vec3, 2> ankle0{};
        double slip = 0;
        double lift = 0;
        double lateralMin = 1;
        double lateralMax = -1;
        int outside = 0;
        for (int i = 0; i <= 1800; ++i) {
            input.timeSeconds = 0.05 * i;
            const biped::Solved r = biped::solve(body, biped::idle(body, tuning, state, input), options);
            const std::array<math::Vec3, 2> ankle{r.bones[biped::ShankR].end, r.bones[biped::ShankL].end};
            if (i == 0) {
                ankle0 = ankle;
            }
            slip = std::max({slip, math::length(ankle[0] - ankle0[0]), math::length(ankle[1] - ankle0[1])});
            for (const biped::Point p : {biped::HeelR, biped::BallR, biped::HeelL, biped::BallL}) {
                lift = std::max(lift, std::abs(r.points[p].y));
            }
            const double heel = std::min(r.points[biped::HeelR].x, r.points[biped::HeelL].x);
            const double toe = std::max(r.points[biped::TipR].x, r.points[biped::TipL].x);
            outside += r.bodyCentreOfMass.x < heel || r.bodyCentreOfMass.x > toe ? 1 : 0;
            lateralMin = std::min(lateralMin, r.bones[biped::Pelvis].start.z);
            lateralMax = std::max(lateralMax, r.bones[biped::Pelvis].start.z);
        }
        check.require(slip < 0.02 * unitsPerCm, "rule: the ankles stay planted (90 s)");
        check.require(lift < 0.3 * unitsPerCm, "rule: the soles stay on the ground");
        check.require(outside == 0, "rule: the centre of mass over the feet");
        check.require((lateralMax - lateralMin) / unitsPerCm > 2, "rule: the weight shifts");
    }
    return check.finish("engine.biped.idle");
}
