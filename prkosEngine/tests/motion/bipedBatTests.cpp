// engine.biped.bat: what prkos::biped does with the things the hands hold - the bat's grip turned in the
// fingers (batGrip, gripStep), the bat kept off the head (batClear), aimed while carried (batAim, its state
// carried over frames) and a held thing kept out of a wall or the ground by the wrist (propFree,
// propClear, the change carried over frames) - against values recorded from the animation prototype
// (.local/player-port/traces/bipedBat.js).
#include "bipedReference.hpp"
#include "motion/biped/src/propClear.hpp"
#include "prkos/motion/biped/bat.hpp"
#include "prkos/motion/biped/props.hpp"
#include "prkos/motion/biped/tuning.hpp"

#include <array>
#include <cstdio>
#include <optional>
#include <string>

using namespace prkos;
using bipedReference::comparePose;
using bipedReference::Json;
using bipedReference::number;
using bipedReference::readOptions;
using bipedReference::readPose;
using bipedReference::vec3;

namespace {

void grip(reference::Check& check, const biped::Tuning& tuning, const biped::Body& body, const Json& doc) {
    for (const Json& c : doc["batGrip"]) {
        const double k = number(c["k"]);
        const math::Vec3 d = c["add"].is_null() ? biped::batGrip(body, tuning, k)
                                                : biped::batGrip(body, tuning, k, number(c["add"]));
        check.near(d, c["dir"], "batGrip " + std::to_string(k));
    }
    for (const Json& c : doc["gripStep"]) {
        check.near(biped::gripStep(number(c[0]), number(c[1]), number(c[2])), c[3], "gripStep");
    }
}

void clear(reference::Check& check, const biped::Tuning& tuning, const biped::Body& body, const Json& doc) {
    int index = 0;
    for (const Json& c : doc["batClear"]) {
        biped::Pose pose = readPose(c["pose"], body);
        const biped::BatClearance result = biped::batClear(body, tuning, pose, readOptions(c["opts"]));
        const std::string at = "batClear " + std::to_string(index++);
        check.equal(static_cast<int>(result), c["result"].get<int>(), at + " result");
        comparePose(check, body, pose, c["out"], at);
    }
}

void props(reference::Check& check, const biped::Tuning& tuning, const bipedReference::Bodies& bodies,
           const bipedReference::Tops& tops, const Json& doc) {
    int index = 0;
    for (const Json& c : doc["props"]) {
        const biped::Body& body = bodies.get(c["body"]);
        const int attachment = body.attachment(c["prop"].get<std::string>());
        check.require(attachment >= 0, "props: the body holds " + c["prop"].get<std::string>());
        if (attachment < 0) {
            continue;
        }
        const biped::SolveOptions options = readOptions(c["opts"]);
        const std::string kind = c["kind"].get<std::string>();
        const double dt = number(c["dt"]);
        biped::WristAngles kept;
        int frame = 0;
        for (const Json& f : c["frames"]) {
            const std::string at = "props " + std::to_string(index) + " frame " + std::to_string(frame++);
            check.near(kept.f, f["adjIn"][0], at + " kept in");
            check.near(kept.d, f["adjIn"][1], at + " kept in");
            check.near(kept.w, f["adjIn"][2], at + " kept in");
            biped::Pose pose = readPose(f["pose"], body);
            double result = 0;
            if (kind == "wall") {
                const double wall = number(f["wall"]);
                const double sign = number(f["wallSign"]);
                const double unitsPerCm = body.unitsPerCm();
                auto penetration = [&](math::Vec3 p, double radiusCm) {
                    return sign * p.x + radiusCm * unitsPerCm - wall;
                };
                result = biped::propFree(body, tuning, pose, attachment, kept, dt, penetration, options);
            } else {
                const biped::Solved r = biped::solve(body, pose, options);
                const std::optional<biped::GroundQuery> ground =
                    kind == "tops" ? std::optional<biped::GroundQuery>(tops) : std::nullopt;
                result = biped::detail::propClear(body, tuning, r, pose, ground, number(f["yNear"]),
                                                  attachment, kept, dt, std::nullopt, c["hand"].get<bool>());
            }
            check.near(result, f["result"], at + " depth");
            check.near(kept.f, f["adj"][0], at + " kept f");
            check.near(kept.d, f["adj"][1], at + " kept d");
            check.near(kept.w, f["adj"][2], at + " kept w");
            comparePose(check, body, pose, f["out"], at);
        }
        ++index;
    }
}

void aim(reference::Check& check, biped::Tuning tuning, const bipedReference::Bodies& bodies,
         const bipedReference::Tops& tops, const Json& doc) {
    tuning.gait.batLow.aim = std::array<double, 2>{number(doc["aim"][0]), number(doc["aim"][1])};
    int index = 0;
    for (const Json& c : doc["batAim"]) {
        const biped::Body& body = bodies.get(c["body"]);
        const biped::SolveOptions options = readOptions(c["opts"]);
        const std::string ground = c["ground"].is_null() ? "" : c["ground"].get<std::string>();
        auto flat = [](double) -> std::optional<double> { return 300.0; };
        auto onTops = [&](double x) { return tops(x, 296); };
        biped::BatAimState state;
        int frame = 0;
        for (const Json& f : c["frames"]) {
            const std::string at = "batAim " + std::to_string(index) + " frame " + std::to_string(frame++);
            biped::BatAimInput input;
            input.dtSeconds = number(f["dt"]);
            input.k = number(f["k"]);
            input.dir = number(c["dir"]);
            if (!c["proj"].is_null()) {
                input.projection = math::ObliqueProjection{number(c["proj"][0]), number(c["proj"][1]), 0};
            }
            if (ground == "flat") {
                input.groundAt = flat;
            } else if (ground == "tops") {
                input.groundAt = onTops;
            }
            biped::Pose pose = readPose(f["pose"], body);
            biped::batAim(body, tuning, pose, options, state, input);
            comparePose(check, body, pose, f["out"], at);
            check.require(state.aim.has_value() && state.smoothed.has_value(), at + " state kept");
            if (state.aim && state.smoothed) {
                check.near(state.aim->f, f["aim"][0], at + " aim f");
                check.near(state.aim->d, f["aim"][1], at + " aim d");
                check.near(state.aim->w, f["aim"][2], at + " aim w");
                check.near(state.smoothed->f, f["smoothed"][0], at + " smoothed f");
                check.near(state.smoothed->d, f["smoothed"][1], at + " smoothed d");
                check.near(state.smoothed->w, f["smoothed"][2], at + " smoothed w");
            }
            check.near(state.errorDeg, f["err"], at + " error");
        }
        ++index;
    }
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: biped_bat_tests <biped-bat-reference.json>\n");
        return 2;
    }
    reference::Check check(argv[1]);
    const Json& doc = check.doc();
    const biped::Tuning tuning;
    const bipedReference::Bodies bodies;
    const bipedReference::Tops tops(doc["tops"]);
    grip(check, tuning, bodies.bat, doc);
    clear(check, tuning, bodies.bat, doc);
    props(check, tuning, bodies, tops, doc);
    aim(check, tuning, bodies, tops, doc);
    return check.finish("engine.biped.bat");
}
