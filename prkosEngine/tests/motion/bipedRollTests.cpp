// engine.biped.roll.*: prkos::biped's roll frame after frame from a drop's landing until it is done, its
// state carried, against values recorded from the animation prototype
// (.local/player-port/traces/bipedRoll.js): 3 to 9.6 m/s, flat and uneven ground, either way, every
// combination of held items, off a slope's top in the air, no ground given, uneven dt and dt = 0; and the
// prototype's own rule for it (motion.js selfTest).
#include "bipedReference.hpp"
#include "bipedWallScenery.hpp"
#include "motion/biped/src/surface.hpp"
#include "prkos/motion/biped/air.hpp"
#include "prkos/motion/biped/roll.hpp"
#include "prkos/motion/biped/tuning.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <limits>
#include <optional>
#include <string>

using namespace prkos;
using bipedReference::Json;
using bipedReference::number;
using bipedReference::vec3;

namespace {

void compareLeg(reference::Check& check, const biped::RollLeg& leg, const Json& j, const std::string& at) {
    check.near(leg.thigh, j[0], at + " thigh");
    check.near(leg.shank, j[1], at + " shank");
    check.near(leg.foot, j[2], at + " foot");
    check.near(leg.toes, j[3], at + " toes");
}

void compareState(reference::Check& check, const biped::Body& body, const biped::RollState& st, const Json& j,
                  const std::string& at) {
    check.near(st.tSeconds, j["t"], at + " t");
    check.near(st.u, j["u"], at + " u");
    check.require(st.done == j["done"].get<bool>(), at + " done");
    for (std::size_t s = 0; s < 2; ++s) {
        const Json& pin = j["pin"][s];
        check.require(st.pin[s].has_value() == !pin.is_null(), at + " pin given");
        if (st.pin[s] && !pin.is_null()) {
            check.near(st.pin[s]->ball, pin[0], at + " pin ball");
            check.near(st.pin[s]->pitch0, pin[1], at + " pin pitch");
            check.near(st.pin[s]->t0, pin[2], at + " pin t0");
            check.require(st.pin[s]->late == (number(pin[3]) != 0), at + " pin late");
        }
        const Json& rel = j["rel"][s];
        check.require(st.released[s].has_value() == !rel.is_null(), at + " release given");
        if (st.released[s] && !rel.is_null()) {
            check.near(st.released[s]->t0, rel[0], at + " release t0");
            compareLeg(check, st.released[s]->from, rel[1], at + " release");
        }
        const Json& ik = j["ikP"][s];
        check.require(st.pinnedLeg[s].has_value() == !ik.is_null(), at + " pinned leg given");
        if (st.pinnedLeg[s] && !ik.is_null()) {
            compareLeg(check, *st.pinnedLeg[s], ik, at + " pinned leg");
        }
    }
    bipedScenery::compareKept(check, body, st.prop, j["prop"], at);
    check.require(st.prevRel.has_value() == !j["prevRel"].is_null(), at + " prevRel given");
    check.require(st.carry.has_value() == !j["carry"].is_null(), at + " carry given");
    if (st.carry && !j["carry"].is_null()) {
        check.near(*st.carry, j["carry"], at + " carry");
    }
    check.require(st.feet.has_value(), at + " feet given");
    if (st.feet) {
        check.near((*st.feet)[0], j["feet"][0], at + " feet R");
        check.near((*st.feet)[1], j["feet"][1], at + " feet L");
    }
    check.near(st.dir, j["dir"], at + " dir");
    const Json& p = j["params"];
    check.near(st.params.u, p[0], at + " params u");
    check.near(st.params.durationSeconds, p[1], at + " params T");
    check.near(st.params.spin, p[2], at + " params spin");
    const std::string pins = p[3].get<std::string>();
    check.require(st.params.pinned[0] == (pins.find('R') != std::string::npos) &&
                      st.params.pinned[1] == (pins.find('L') != std::string::npos),
                  at + " params pins");
}

void rolls(reference::Check& check, const bipedReference::Bodies& bodies, const Json& doc) {
    const biped::Tuning tuning;
    for (const Json& seq : doc["sequences"]) {
        const biped::Body& body = bodies.get(seq["body"]);
        const std::string name = seq["name"].get<std::string>();
        const Json& s = seq["start"];
        biped::RollState state;
        biped::rollStart(body, tuning, state,
                         {.prevPose = bipedReference::readPose(s["prevPose"], body),
                          .prevX = bipedScenery::optionalNumber(s["prevX"]),
                          .prevY = bipedScenery::optionalNumber(s["prevY"]),
                          .enterSeconds = bipedScenery::optionalNumber(s["tEnter"])});
        for (const biped::Bone b : tuning.limb) {
            check.require(state.from[b].has_value(), name + " from given");
            if (state.from[b]) {
                check.near(*state.from[b], seq["from"][b], name + " from");
            }
        }
        check.near(state.enterSeconds, seq["tEnter"], name + " tEnter");
        std::optional<bipedScenery::Segments> ground;
        if (!seq["ground"].is_null()) {
            ground.emplace(seq["ground"]);
        }
        biped::RollInput input;
        input.yawDeg = number(seq["yaw"]);
        input.cheat = bipedScenery::cheatOf(seq["cheat"]);
        input.base = bipedScenery::baseOf(seq["base"]);
        if (ground) {
            input.ground = biped::GroundQuery(*ground);
        }
        int frame = 0;
        for (const Json& f : seq["frames"]) {
            const std::string at = name + " frame " + std::to_string(frame++);
            const Json& in = f["in"];
            input.x = number(in[0]);
            input.y = number(in[1]);
            input.vx = number(in[2]);
            input.dtSeconds = number(in[3]);
            input.air = number(in[4]) != 0;
            const biped::Pose pose = biped::roll(body, tuning, state, input);
            bipedReference::comparePose(check, body, pose, f["out"], at);
            compareState(check, body, state, f["st"], at);
        }
        check.require(state.done, name + " done at the end");
    }
}

/// The prototype's rule (motion.js selfTest): the roll from a double jump's landing pose (120 Hz, flat
/// ground) at 3, 6 and 9.6 m/s turns once; the body always on the ground (its lowest point within 2 cm of
/// it), nothing more than 2.5 cm in it, what the hands hold included; the head never bears; a pinned foot's
/// ball joint stays put (within 1 cm).
void rules(reference::Check& check, const biped::Body& body) {
    const biped::Tuning tuning;
    const double S = body.unitsPerCm();
    const biped::SolveOptions fo{.cheat = biped::Cheat{10, 20, 25}};
    const auto ground = [](double /*x*/, double /*yNear*/) -> std::optional<double> { return 0.0; };
    for (const double vms : {3.0, 6.0, 9.6}) {
        const double g = 2200;
        const double dt = 1.0 / 120;
        const double vx = vms * 100 * S;
        const std::array<rig::JointParams, rig::maxBones> base = biped::namedPose("stand");
        double x = 0;
        double vy = 900;
        double y = -30;
        std::optional<biped::Pose> last;
        double lx = 0;
        double ly = 0;
        biped::AirState as;
        biped::airStart(body, tuning, as, {.kind = biped::AirKind::Jump});
        for (int i = 0; i < 60 && y < 0; ++i) {
            vy += g * dt;
            x += vx * dt;
            y = std::min(0.0, y + vy * dt);
            last = biped::air(body, tuning, as,
                              {.x = x,
                               .y = y,
                               .vx = vx,
                               .vy = vy,
                               .g = g,
                               .dtSeconds = dt,
                               .cheat = fo.cheat,
                               .base = base,
                               .ground = ground});
            lx = x;
            ly = y;
        }
        biped::RollState rs;
        biped::rollStart(body, tuning, rs, {.prevPose = last, .prevX = lx, .prevY = ly});
        int n = 0;
        double deep = -std::numeric_limits<double>::infinity();
        double floating = -std::numeric_limits<double>::infinity();
        double head = std::numeric_limits<double>::infinity();
        double drift = 0;
        double spinMax = 0;
        std::array<std::optional<biped::RollPin>, 2> prevPin{};
        std::array<math::Vec3, 2> prevBall{};
        while (!rs.done && n < 240) {
            x += vx * dt;
            n++;
            const biped::Pose pose = biped::roll(body, tuning, rs,
                                                 {.x = x,
                                                  .y = 0,
                                                  .vx = vx,
                                                  .dtSeconds = dt,
                                                  .cheat = fo.cheat,
                                                  .base = base,
                                                  .ground = ground});
            const biped::Solved r = biped::solve(body, pose, fo);
            deep = std::max(deep, biped::detail::groundPen(body, r, ground, 0, true) / S);
            floating = std::max(floating, -biped::detail::groundPen(body, r, ground, 0, false) / S);
            head = std::min(head, -r.points[biped::HeadCentre].y / S - 9.5);
            spinMax = std::max(spinMax, -pose.spin);
            for (const biped::Side s : biped::sides) {
                const std::size_t i = biped::index(s);
                const std::optional<biped::RollPin>& pn = rs.pin[i];
                const math::Vec3 m = r.bones[biped::sided(biped::FootR, s)].end;
                // The same pin as the last frame's: not let go and pinned again since.
                const bool same =
                    pn && prevPin[i] && pn->t0 == prevPin[i]->t0 && pn->late == prevPin[i]->late;
                if (same) {
                    drift = std::max(drift, math::length(m - prevBall[i]) / S);
                }
                prevPin[i] = pn;
                prevBall[i] = m;
            }
        }
        check.require(rs.done && std::abs(spinMax - 2 * 3.14159265358979323846) < 0.05 && deep < 2.5 &&
                          floating < 2 && head > 1 && drift < 1,
                      "rule: roll at " + std::to_string(vms) +
                          " m/s: one turn, on the ground, nothing in it");
    }
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: biped_roll_tests <biped-roll-*.json>\n");
        return 2;
    }
    reference::Check check(argv[1]);
    const bipedReference::Bodies bodies;
    rolls(check, bodies, check.doc());
    rules(check, bodies.bat);
    return check.finish("engine.biped.roll");
}
