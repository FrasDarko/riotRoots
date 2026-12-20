// engine.biped.air.*: prkos::biped's air frame after frame, its state carried, and the landing's impact and
// absorption, against values recorded from the animation prototype (.local/player-port/traces/bipedAir.js):
// jumps standing and running, falls off a ledge and into nothing, a wall jump, a jump out of a roll with the
// jump's curve held, double jumps with and without a salto, uneven dt; landings of drops up to past the
// roll's.
#include "bipedReference.hpp"
#include "prkos/motion/biped/air.hpp"
#include "prkos/motion/biped/landing.hpp"
#include "prkos/motion/biped/tuning.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <optional>
#include <string>
#include <vector>

using namespace prkos;
using bipedReference::Json;
using bipedReference::number;
using bipedReference::vec3;

namespace {

std::optional<double> optionalNumber(const Json& j) {
    return j.is_null() ? std::nullopt : std::optional(number(j));
}

biped::AirKind kindOf(const Json& j) {
    const std::string k = j.get<std::string>();
    return k == "fall" ? biped::AirKind::Fall : k == "wall" ? biped::AirKind::Wall : biped::AirKind::Jump;
}

// What the pelvis may move by in one frame against the box while the first take-off's carry fades, units.
constexpr double carryStep = 6;

// `carried`: the carry's clock too (not after a double jump, see `flights`).
void compareState(reference::Check& check, const biped::AirState& st, const Json& j, const std::string& at,
                  bool carried) {
    check.near(st.tSeconds, j["t"], at + " t");
    check.require(st.kind == kindOf(j["kind"]), at + " kind");
    check.require(st.lead.has_value() == !j["lead"].is_null(), at + " lead given");
    if (st.lead && !j["lead"].is_null()) {
        check.require(*st.lead == bipedReference::side(j["lead"]), at + " lead");
    }
    check.near(st.run, j["run"], at + " run");
    check.require(st.landing.has_value() == !j["landing"].is_null(), at + " landing given");
    if (st.landing && !j["landing"].is_null()) {
        check.near(st.landing->tSeconds, j["landing"][0], at + " landing t");
        check.near(st.landing->x, j["landing"][1], at + " landing x");
        check.near(st.landing->y, j["landing"][2], at + " landing y");
    }
    check.require(st.flip.has_value() == !j["flip"].is_null(), at + " flip given");
    if (st.flip && !j["flip"].is_null()) {
        check.near(st.flip->tSeconds, j["flip"][0], at + " flip t");
        check.near(st.flip->u, j["flip"][1], at + " flip u");
        check.near(st.flip->durationSeconds, j["flip"][2], at + " flip T");
    }
    check.require(st.wantFlip == j["wantFlip"].get<bool>(), at + " wantFlip");
    check.require(st.spinCarry.has_value() == !j["spinC"].is_null(), at + " spin carry given");
    if (st.spinCarry && !j["spinC"].is_null()) {
        check.near(st.spinCarry->spin, j["spinC"][0], at + " spin carry");
        check.near(st.spinCarry->tilt, j["spinC"][1], at + " spin carry tilt");
        check.near(st.spinCarry->tSeconds, j["spinC"][2], at + " spin carry t");
    }
    check.near(st.wUp, j["wUp"], at + " wUp");
    check.require(st.y0.has_value() == !j["y0"].is_null(), at + " y0 given");
    if (st.y0 && !j["y0"].is_null()) {
        check.near(*st.y0, j["y0"], at + " y0");
    }
    check.require(st.carry.has_value() == !j["carry"].is_null(), at + " carry given");
    if (st.carry && !j["carry"].is_null()) {
        check.near(st.carry->dy, j["carry"][0], at + " carry dy");
        check.near(st.carry->dx, j["carry"][1], at + " carry dx");
        if (carried) {
            check.near(st.carry->t0, j["carry"][2], at + " carry t0");
        }
    }
    const Json& p = j["params"];
    check.near(st.params.tLand, p[0], at + " tLand");
    check.near(st.params.wLand, p[1], at + " wLand");
    check.near(st.params.wTuck, p[2], at + " wTuck");
    check.near(st.params.wUp, p[3], at + " params wUp");
    check.require(st.params.flip == (number(p[4]) != 0), at + " params flip");
}

void flights(reference::Check& check, const bipedReference::Bodies& bodies, const Json& doc) {
    const biped::Tuning tuning;
    for (const Json& seq : doc["sequences"]) {
        const biped::Body& body = bodies.get(seq["body"]);
        const Json& s = seq["start"];
        biped::AirStartInput start{
            .kind = kindOf(s["kind"]),
            .prevPose = s["prevPose"].is_null()
                            ? std::nullopt
                            : std::optional(bipedReference::readPose(s["prevPose"], body)),
            .prevX = optionalNumber(s["prevX"]),
            .prevY = optionalNumber(s["prevY"]),
            .lead = s["lead"].is_null() ? std::nullopt : std::optional(bipedReference::side(s["lead"])),
            .run = number(s["run"])};
        biped::AirState state;
        biped::airStart(body, tuning, state, start);
        std::vector<bipedReference::Tops> tops;
        if (!seq["tops"].is_null()) {
            for (const Json& t : seq["tops"]) {
                tops.emplace_back(t);
            }
        }
        biped::AirInput input;
        input.yawDeg = number(seq["yaw"]);
        if (!seq["cheat"].is_null()) {
            input.cheat =
                biped::Cheat{number(seq["cheat"][0]), number(seq["cheat"][1]), number(seq["cheat"][2])};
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
        input.g = number(seq["g"]);
        input.maxFall = number(seq["maxFall"]);
        input.halfWidth = number(seq["hw"]);
        const double holdVy = seq["holdVy"].is_null() ? 0 : number(seq["holdVy"]);
        int frame = 0;
        // At a double jump the prototype starts the clock of the first take-off's carry again, and the pelvis
        // jumps back by all of it in one frame. Ours fades on: from there the root is not compared, its
        // distance from the box changes without a jump instead.
        bool twice = false;
        std::optional<math::Vec3> offBefore;
        for (const Json& f : seq["frames"]) {
            const std::string at = seq["name"].get<std::string>() + " frame " + std::to_string(frame++);
            const Json& in = f["in"];
            if (!in[7].is_null()) {
                biped::airDouble(state, in[7].get<bool>());
                twice = state.carry.has_value();
            }
            input.x = number(in[0]);
            input.y = number(in[1]);
            input.vx = number(in[2]);
            input.vy = number(in[3]);
            input.dtSeconds = number(in[4]);
            input.ground.reset();
            if (!in[5].is_null()) {
                input.ground = biped::GroundQuery(tops[static_cast<std::size_t>(in[5].get<int>())]);
            }
            const int hold = in[6].is_null() ? 0 : in[6].get<int>();
            const auto path = [&](int step, double /*dt*/) -> std::optional<double> {
                return step < hold ? std::optional(holdVy) : std::nullopt;
            };
            input.vyPath.reset();
            if (hold > 0) {
                input.vyPath = path;
            }
            const biped::Pose pose = biped::air(body, tuning, state, input);
            bipedReference::comparePose(check, body, pose, f["out"], at, !twice);
            compareState(check, state, f["st"], at, !twice);
            const math::Vec3 off{pose.root.x - input.x, pose.root.y - input.y, pose.root.z};
            if (twice && offBefore) {
                const double moved = std::hypot(off.x - offBefore->x, off.y - offBefore->y);
                check.require(moved < carryStep, at + ": the pelvis moved by " + std::to_string(moved) +
                                                     " units against the box");
            }
            offBefore = off;
        }
    }
}

void landings(reference::Check& check, const Json& doc) {
    const biped::Tuning tuning;
    for (const Json& c : doc["impacts"]) {
        const std::string at = "landing vy " + std::to_string(number(c["vy"])) + " g " +
                               std::to_string(number(c["g"])) + " run " + std::to_string(number(c["run"]));
        biped::Landing impact = biped::landing(tuning, number(c["vy"]), number(c["g"]), number(c["run"]));
        const std::array<double, 5> values{impact.heightM, impact.kneeDeg, impact.kneeFullDeg,
                                           impact.peakSeconds, impact.dropCm};
        for (std::size_t i = 0; i < values.size(); ++i) {
            check.near(values[i], c["out"][i], at);
        }
        if (!c["over"].is_null()) {
            impact.recoverySeconds = optionalNumber(c["over"][0]);
            impact.backCm = optionalNumber(c["over"][1]);
            impact.leanDeg = optionalNumber(c["over"][2]);
        }
        for (const Json& a : c["at"]) {
            const std::optional<biped::Absorption> dip = biped::landAt(tuning, number(a[0]), impact);
            check.require(dip.has_value() == !a[1].is_null(), at + " absorption given");
            if (dip && !a[1].is_null()) {
                check.near(dip->dropCm, a[1][0], at + " drop");
                check.near(dip->backCm, a[1][1], at + " back");
                check.near(dip->leanDeg, a[1][2], at + " lean");
            }
        }
    }
}

/// The prototype's own rules for the air (motion.js selfTest): a full jump with a double jump at its apex
/// over flat ground (2200 u/s^2, 720 / 640 u/s, 120 Hz) keeps the centre of mass on the box's path, the salto
/// turns once and is done by the contact; a full jump lands soft, a hop stiff.
void rules(reference::Check& check, const biped::Body& body) {
    const biped::Tuning tuning;
    const double S = body.unitsPerCm();
    const double g = 2200;
    const double dt = 1.0 / 120;
    const biped::SolveOptions fo{.cheat = biped::Cheat{10, 20, 25}};
    biped::Pose standing;
    standing.joints = biped::namedPose("stand");
    const math::Vec3 c0 = biped::solve(body, biped::grounded(body, standing, 0, 0, fo), fo).centreOfMass;
    const auto flat = [](double /*x*/, double /*yNear*/) -> std::optional<double> { return 0.0; };
    biped::AirState state;
    biped::airStart(body, tuning, state, {.kind = biped::AirKind::Jump});
    double x = 0;
    double y = 0;
    const double vx = 120;
    double vy = -720;
    double err = 0;
    double spinMax = 0;
    double spinAtLand = 0;
    for (int i = 0; i < 600; ++i) {
        vy += g * dt;
        x += vx * dt;
        y += vy * dt;
        if (i == 38) {
            vy = -640;
            biped::airDouble(state, true);
        }
        if (y >= 0) {
            break;
        }
        const biped::Pose pose = biped::air(body, tuning, state,
                                            {.x = x,
                                             .y = y,
                                             .vx = vx,
                                             .vy = vy,
                                             .g = g,
                                             .dtSeconds = dt,
                                             .cheat = fo.cheat,
                                             .base = standing.joints,
                                             .ground = flat});
        const biped::Solved r = biped::solve(body, pose, fo);
        if (y < -20) {
            err = std::max(err, math::length(r.centreOfMass - (c0 + math::Vec3{x, y, 0})) / S);
        }
        spinMax = std::max(spinMax, std::abs(pose.spin));
        spinAtLand = pose.spin;
    }
    check.require(err < 0.5, "rule: air: the centre of mass on the physics path");
    check.require(std::abs(spinMax - 2 * 3.14159265358979323846) < 0.05 && std::abs(spinAtLand) < 1e-6,
                  "rule: air: the double jump's salto turns once, done by the contact");
    const biped::Landing full = biped::landing(tuning, 720, g);
    const biped::Landing hop = biped::landing(tuning, 300, g);
    check.require(full.kneeDeg >= 80 && full.kneeDeg <= 117 && hop.kneeDeg < 60,
                  "rule: landing: a full jump lands soft, a hop stiff");
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: biped_air_tests <biped-air-*.json>\n");
        return 2;
    }
    reference::Check check(argv[1]);
    const bipedReference::Bodies bodies;
    if (check.doc().contains("impacts")) {
        landings(check, check.doc());
        rules(check, bodies.bat);
    } else {
        flights(check, bodies, check.doc());
    }
    return check.finish("engine.biped.air");
}
