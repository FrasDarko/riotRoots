// engine.biped.swing.look: prkos::biped's head look followed over time - a ball ahead, overhead, behind on
// either side, swinging round, fading out, with uneven frame times, over a few poses and cheats - against
// values recorded from the animation prototype (.local/player-port/traces/bipedSwing.js): the neck's and the
// head's joint parameters and the followed yaw and pitch, every frame.
#include "bipedReference.hpp"
#include "prkos/motion/biped/look.hpp"

#include <cstdio>
#include <string>

using namespace prkos;
using bipedReference::Json;
using bipedReference::number;
using bipedReference::vec3;

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: biped_swing_look_tests <biped-swing-look-reference.json>\n");
        return 2;
    }
    reference::Check check(argv[1], 1e-9);
    const bipedReference::Bodies bodies;
    const biped::Body& body = bodies.bat;
    const biped::LookTuning tuning;
    for (const Json& run : check.doc()["runs"]) {
        const std::string name = run["name"].get<std::string>();
        const biped::Pose pose = bipedReference::readPose(run["pose"], body);
        biped::SolveOptions options;
        if (!run["cheat"].is_null()) {
            options.cheat =
                biped::Cheat{number(run["cheat"][0]), number(run["cheat"][1]), number(run["cheat"][2])};
        }
        biped::LookState state;
        int i = 0;
        for (const Json& f : run["frames"]) {
            const std::string at = name + " frame " + std::to_string(i++);
            std::optional<math::Vec3> target;
            if (!f["target"].is_null()) {
                target = vec3(f["target"]);
            }
            const biped::Pose out =
                biped::lookAt(body, tuning, pose, target, number(f["k"]), options, state, number(f["dt"]));
            check.near(out.joints[biped::Neck], f["neck"], at + " neck");
            check.near(out.joints[biped::Head], f["head"], at + " head");
            check.require(!out.hasRotation(biped::Neck) && !out.hasRotation(biped::Head),
                          at + " rotations cleared");
            check.near(state.y, f["ls"]["y"], at + " yaw");
            check.near(state.p, f["ls"]["p"], at + " pitch");
            check.near(state.vy, f["ls"]["vy"], at + " yaw rate");
            check.near(state.vp, f["ls"]["vp"], at + " pitch rate");
        }
    }
    return check.finish("engine.biped.swing.look");
}
