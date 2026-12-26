// engine.biped.quality: prkos::biped's motion-quality measures against values recorded from the animation
// prototype (.local/player-port/traces/bipedQuality.js): SPARC and LDLJ of speed profiles, the five synthetic
// terrains, and the gait scenario over speed ramps on each; then rules of the measures themselves (a
// minimum-jerk reach is smoother than a spiked one).
#include "bipedReference.hpp"
#include "prkos/motion/biped/quality.hpp"
#include "prkos/motion/biped/tuning.hpp"

#include <cstdio>
#include <string>
#include <vector>

using namespace prkos;
using bipedReference::Json;
using bipedReference::number;

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: biped_quality_tests <biped-quality-reference.json>\n");
        return 2;
    }
    reference::Check check(argv[1], 1e-9);
    const bipedReference::Bodies bodies;
    // (the recorded stride is the same whatever the slope; what ours is downhill: game.layered.slopes)
    biped::Tuning tuning;
    tuning.gait.downhill.fromDeg = 90;
    tuning.gait.downhill.fullDeg = 91;
    for (const Json& p : check.doc()["profiles"]) {
        std::vector<double> speed;
        for (const Json& v : p["speed"]) {
            speed.push_back(number(v));
        }
        const std::string at = "profile " + p["name"].get<std::string>();
        const double dt = number(p["dt"]);
        const double fc = p["fc"].is_null() ? 20 : number(p["fc"]);
        const double thr = p["thr"].is_null() ? 0.05 : number(p["thr"]);
        check.near(biped::sparc(speed, dt, fc, thr), p["sparc"], at + " sparc");
        check.near(biped::ldlj(speed, dt), p["ldlj"], at + " ldlj");
    }
    const std::array<biped::Terrain, 5> terrains{biped::Terrain::Flat, biped::Terrain::Steps,
                                                 biped::Terrain::Slopes, biped::Terrain::Bumps,
                                                 biped::Terrain::Gaps};
    std::size_t t = 0;
    for (const Json& g : check.doc()["terrains"]) {
        const std::string at = "terrain " + g["name"].get<std::string>();
        for (std::size_t i = 0; i < g["xs"].size(); ++i) {
            const std::optional<double> y = biped::terrainHeightCm(terrains[t], number(g["xs"][i]));
            const bool gap = g["ys"][i].is_null();
            check.require(y.has_value() == !gap, at + " gap at " + std::to_string(i));
            if (y && !gap) {
                check.near(*y, g["ys"][i], at + " height at " + std::to_string(i));
            }
        }
        ++t;
    }
    for (const Json& s : check.doc()["scenarios"]) {
        const std::string at = "scenario " + s["name"].get<std::string>();
        biped::QualityScenario scenario;
        if (!s["v0"].is_null()) {
            scenario.fromMs = number(s["v0"]);
        }
        if (!s["v1"].is_null()) {
            scenario.toMs = number(s["v1"]);
        }
        if (!s["acc"].is_null()) {
            scenario.accelerationMs2 = number(s["acc"]);
        }
        if (!s["cruise"].is_null()) {
            scenario.cruiseSeconds = number(s["cruise"]);
        }
        if (!s["input"].is_null() && s["input"].contains("crouch")) {
            scenario.input.crouch = number(s["input"]["crouch"]);
        }
        const std::string ground = s["ground"].is_null() ? "" : s["ground"].get<std::string>();
        const biped::Terrain terrain = ground == "steps"    ? biped::Terrain::Steps
                                       : ground == "slopes" ? biped::Terrain::Slopes
                                       : ground == "bumps"  ? biped::Terrain::Bumps
                                       : ground == "gaps"   ? biped::Terrain::Gaps
                                                            : biped::Terrain::Flat;
        const auto height = [&](double xCm) { return biped::terrainHeightCm(terrain, xCm); };
        if (!ground.empty()) {
            scenario.ground = height;
        }
        const biped::QualityReport r = biped::gaitScenario(bodies.bat, tuning, scenario);
        const Json& o = s["out"];
        if (ground == "steps") {
            // The prototype's pelvis sinks without end when a step is out of a leg's reach; ours goes down by
            // a part of the leg (mostLowered), which is meant to leave the feet nearer their places.
            check.equal(r.frames, static_cast<int>(number(o[6])), at + " frames");
            check.require(r.penetration < number(o[1]), at + ": less into the ground than the prototype");
            check.require(r.pop < number(o[3]), at + ": smaller pops than the prototype's");
            check.require(r.ikMiss < number(o[5]), at + ": feet nearer their places than the prototype's");
            continue;
        }
        check.near(r.drift, o[0], at + " drift");
        check.near(r.penetration, o[1], at + " penetration");
        check.near(r.hover, o[2], at + " hover");
        check.near(r.pop, o[3], at + " pop");
        check.near(r.popAt, o[4], at + " pop time");
        check.near(r.ikMiss, o[5], at + " ik miss");
        check.equal(r.frames, static_cast<int>(number(o[6])), at + " frames");
        check.near(r.pelvisLdlj, o[7], at + " pelvis ldlj");
        check.near(r.pelvisSparc, o[8], at + " pelvis sparc");
    }

    // Rules of the measures (the notes' reference values): a minimum-jerk reach is about -1.40 by SPARC,
    // and a single-sample spike drops LDLJ sharply while SPARC hardly moves.
    {
        std::vector<double> reach;
        for (int i = 0; i < 120; ++i) {
            const double u = i / 119.0;
            reach.push_back(30 * u * u * u * (10 - 15 * u + 6 * u * u) * (1 - u) * 4);
        }
        std::vector<double> spiked = reach;
        spiked[60] += 0.5;
        check.require(biped::sparc(reach, 1.0 / 120) < -1.2 && biped::sparc(reach, 1.0 / 120) > -1.7,
                      "rule: a minimum-jerk reach is about -1.4 by SPARC");
        check.require(biped::ldlj(spiked, 1.0 / 120) < biped::ldlj(reach, 1.0 / 120) - 2,
                      "rule: a spike drops LDLJ");
    }
    return check.finish("engine.biped.quality");
}
