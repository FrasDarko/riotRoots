// engine.biped.swing.*: prkos::biped's bat swing frame after frame - the state machine, the overlay's pose,
// the bat's points, the strike plans and the plan's bat against the drawn one - over scripted runs (taps and
// full charges, both modes, every aim, standing, moving and in the air, the release delay, cut off mid-swing,
// uneven and zero frame times) against values recorded from the animation prototype
// (.local/player-port/traces/bipedSwing.js). Every frame is stepped; the recorded ones are compared.
//
// Two tolerances. The state machine, the plans, the body's turns and the legs follow the prototype to 1e-9.
// What comes out of the arms' search (the arms' joints and what they carry - the roll and swivel kept, the
// excess over the ranges, the bat's points) is compared to `armTolerance`: the search accepts a step only if
// it lowers the cost by more than 1e-9 and its Newton polish stops on a step under 1e-4 deg, so a last-digit
// difference of the two languages' sin and cos can end it on another side of such a decision, a few 1e-8 deg
// from the other's answer (up to 7e-5 where the cost is flat along a joint's range), and the arm memory
// carries it on. The bat's points are the hand's rotation, not the arm's, but follow the clamped joints.
#include "bipedReference.hpp"
#include "prkos/motion/biped/swing.hpp"
#include "prkos/motion/biped/tuning.hpp"

#include <array>
#include <cmath>
#include <cstdio>
#include <string>

using namespace prkos;
using biped::SwingQuantities;
using bipedReference::Json;
using bipedReference::number;
using bipedReference::vec3;

namespace {

/// The tolerance of what the arms' search decides (relative; see the file comment).
constexpr double armTolerance = 2e-4;

constexpr std::array<double SwingQuantities::*, 13> fields{
    &SwingQuantities::a,  &SwingQuantities::r,   &SwingQuantities::e,  &SwingQuantities::b,
    &SwingQuantities::eb, &SwingQuantities::pel, &SwingQuantities::ch, &SwingQuantities::fl,
    &SwingQuantities::sh, &SwingQuantities::dr,  &SwingQuantities::fx, &SwingQuantities::fy,
    &SwingQuantities::fz};

void compareQuantities(reference::Check& check, const SwingQuantities& q, const Json& j,
                       const std::string& what) {
    for (std::size_t k = 0; k < fields.size(); ++k) {
        check.near(q.*fields[k], j[k], what + " [" + std::to_string(k) + "]");
    }
}

void comparePlan(reference::Check& check, const biped::StrikePlan& p, const Json& j,
                 const std::string& what) {
    compareQuantities(check, p.L, j["L"], what + " L");
    compareQuantities(check, p.C, j["C"], what + " C");
    compareQuantities(check, p.F, j["F"], what + " F");
    check.require(p.two == (number(j["two"]) != 0), what + " two");
    check.near(p.cS, j["cS"], what + " charge");
    check.near(p.frame, j["frame"], what + " frame");
    check.near(p.mB, j["mB"], what + " mB");
    check.near(p.D, j["D"], what + " D");
    check.near(p.Tc, j["Tc"], what + " Tc");
    check.near(p.Tf0, j["Tf0"], what + " Tf0");
    check.near(p.Tf, j["Tf"], what + " Tf");
    check.near(p.sB, j["sB"], what + " sB");
    check.near(p.sA, j["sA"], what + " sA");
}

biped::SwingFrame readFrame(const Json& j) {
    return {vec3(j["C0"]), reference::quat(j["Rh"]), number(j["S"]), number(j["standK"]), vec3(j["v"])};
}

bool has(const Json& j, const char* key) {
    return j.contains(key) && !j[key].is_null();
}

/// `bipedReference::comparePose` with the arms' joints held to the arms' tolerance.
void comparePoseSplit(reference::Check& check, reference::Check& arm, const biped::Body& body,
                      const biped::Pose& pose, const Json& j, const std::string& what, bool freeOverhead) {
    for (std::size_t i = 0; i < j["j"].size(); ++i) {
        const biped::Bone b = static_cast<biped::Bone>(i);
        if (freeOverhead && (b == biped::UpperarmL || b == biped::ForearmL)) {
            // The free elbow now clears the shoulder (engine.animator.action).
            const auto limited = rig::clampParams(body.bone(b), pose.joints[i]);
            check.require(math::length(limited - pose.joints[i]) < 1e-6, what + " free arm in range");
            continue;
        }
        const bool isArm = b == biped::UpperarmR || b == biped::ForearmR || b == biped::HandR ||
                           b == biped::UpperarmL || b == biped::ForearmL || b == biped::HandL;
        reference::Check& c = isArm ? arm : check;
        const std::string at = what + " " + body.skeleton().bone(static_cast<int>(i)).id;
        if (j["j"][i].is_null()) {
            c.require(pose.joints[i].x == 0 && pose.joints[i].y == 0 && pose.joints[i].z == 0,
                      at + " no joint");
        } else {
            c.near(pose.joints[i], j["j"][i], at + " joint");
        }
        c.require(pose.hasRotation(b) == !j["q"][i].is_null(), at + " rotation given");
        if (!j["q"][i].is_null() && pose.hasRotation(b)) {
            c.near(pose.rotations[i], j["q"][i], at + " rotation");
        }
    }
    check.near(pose.root, j["root"], what + " root");
    check.near(pose.yawDeg, j["yaw"], what + " yaw");
    check.near(pose.spin, j["spin"], what + " spin");
    check.near(pose.tilt, j["tilt"], what + " tilt");
    check.near(pose.wspin, j["wspin"], what + " wspin");
    for (std::size_t s = 0; s < 2; ++s) {
        const bool recorded = !j["curl"].is_null() && !j["curl"][s].is_null();
        check.require(pose.curl[s].has_value() == recorded, what + " curl given");
        if (recorded && pose.curl[s]) {
            check.near(*pose.curl[s], j["curl"][s], what + " curl");
        }
    }
    const int bat = body.attachment("bat");
    const auto grip = pose.attachmentDirection[static_cast<std::size_t>(bat)];
    check.require(grip.has_value() == !j["grip"].is_null(), what + " grip given");
    if (grip && !j["grip"].is_null()) {
        check.near(*grip, j["grip"], what + " grip");
    }
    check.near(pose.breath, j["breath"], what + " breath");
    check.require(pose.gripK.has_value() == !j["gripK"].is_null(), what + " gripK given");
    if (pose.gripK && !j["gripK"].is_null()) {
        check.near(*pose.gripK, j["gripK"], what + " gripK");
    }
}

const char* phaseName(biped::SwingPhase p) {
    return p == biped::SwingPhase::Off ? "off" : p == biped::SwingPhase::Wind ? "wind" : "strike";
}

const char* kindName(biped::SwingEvent::Kind k) {
    return k == biped::SwingEvent::Kind::Strike    ? "strike"
           : k == biped::SwingEvent::Kind::Contact ? "contact"
                                                   : "end";
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: biped_swing_tests <biped-swing-*-reference.json>\n");
        return 2;
    }
    reference::Check check(argv[1], 1e-9);
    reference::Check arm(argv[1], armTolerance);
    const bipedReference::Bodies bodies;
    const biped::Body& body = bodies.bat;
    const biped::Tuning tuning;
    const biped::SwingTuning swing;
    for (const Json& run : check.doc()["runs"]) {
        const std::string name = run["name"].get<std::string>();
        double plannedWorst = 0;
        int plannedFrames = 0;
        biped::SolveOptions options;
        if (!run["cheat"].is_null()) {
            options.cheat =
                biped::Cheat{number(run["cheat"][0]), number(run["cheat"][1]), number(run["cheat"][2])};
        }
        options.rhythm = run["rhythm"].get<bool>();
        const biped::Pose base = bipedReference::readPose(run["base"], body);
        biped::SwingState state(swing);
        if (!run["aim0"].is_null()) {
            state.aim = number(run["aim0"]);
            state.frame = number(run["aim0"]);
        }
        const Json& frames = run["frames"];
        std::size_t next = 0;
        int i = 0;
        for (const Json& s : run["segs"]) {
            biped::SwingInput input;
            input.held = s["held"].get<bool>();
            input.aim = number(s["aim"]);
            input.allowed = s["allowed"].get<bool>();
            if (!s["mode"].is_null()) {
                input.mode = s["mode"].get<std::string>() == "jump" ? biped::SwingTuning::Mode::Jump
                                                                    : biped::SwingTuning::Mode::Hold;
            }
            input.chargeSeconds = number(s["charge"]);
            input.speed = number(s["speed"]);
            input.delaySeconds = number(s["D"]);
            if (!s["wait"].is_null()) {
                input.waitSeconds = number(s["wait"]);
            }
            biped::SwingPoseInput poseInput;
            poseInput.solve = options;
            poseInput.air = s["air"].get<bool>();
            poseInput.moving = s["moving"].get<bool>();
            poseInput.gripK = number(s["gripK"]);
            if (!s["groundY"].is_null()) {
                poseInput.groundY = number(s["groundY"]);
            }
            poseInput.wantFrame = s["frame"].get<bool>();
            const double dt = number(s["dt"]);
            poseInput.dtSeconds = dt;
            for (int k = 0; k < s["n"].get<int>(); ++k, ++i) {
                const Json* rec =
                    next < frames.size() && frames[next]["i"].get<int>() == i ? &frames[next] : nullptr;
                const std::string at = name + " frame " + std::to_string(i);
                if (rec != nullptr && has(*rec, "probe")) {
                    const Json& pr = (*rec)["probe"];
                    for (const auto& [key, speed] : {std::pair<const char*, double>{"strikePlan", 1},
                                                     {"strikePlanFast", 2.5},
                                                     {"strikePlanDefault", 0}}) {
                        const std::optional<biped::StrikePlan> plan =
                            biped::swingStrikePlan(swing, state, speed);
                        check.require(plan.has_value() == !pr[key].is_null(), at + " " + key + " exists");
                        if (plan && !pr[key].is_null()) {
                            comparePlan(check, *plan, pr[key], at + " " + key);
                        }
                    }
                    for (const char* key : {"release", "releaseAim"}) {
                        const std::optional<biped::SwingReleasePlan> plan = biped::swingReleasePlan(
                            swing, state, input, dt,
                            std::string(key) == "releaseAim" ? std::optional<double>(-15) : std::nullopt);
                        check.require(plan.has_value() == !pr[key].is_null(), at + " " + key + " exists");
                        if (plan && !pr[key].is_null()) {
                            check.equal(plan->frames, pr[key]["n"].get<int>(), at + " " + key + " frames");
                            comparePlan(check, plan->state.strike, pr[key]["plan"], at + " " + key);
                            check.require(plan->state.z >= state.z && plan->state.z <= 1,
                                          at + " " + key + " release continues the load");
                        }
                    }
                }
                const double previousZ = state.z;
                const biped::SwingEvents events = biped::swingUpdate(swing, state, input, dt);
                const biped::Pose pose = biped::swingPose(body, tuning, swing, state, base, poseInput);
                // The plan's bat against the drawn one over every frame of the hitting part (the prototype
                // claims 0.1 u for the aims it was fitted for; an aim behind her puts the arms out of range).
                if (state.phase == biped::SwingPhase::Strike && state.active && state.bodyFrame &&
                    state.drawn) {
                    const biped::SwingBatPlan plan =
                        biped::swingPlanBat(body, swing, state.strike, state.t, *state.bodyFrame);
                    if (plan.active) {
                        const biped::Solved drawn = biped::solve(body, pose, options);
                        const std::optional<biped::SwingBat> thing = biped::swingBat(body, swing, drawn);
                        plannedWorst = std::max({plannedWorst, math::length(plan.knob - thing->knob),
                                                 math::length(plan.cop - thing->cop)});
                        ++plannedFrames;
                    }
                }
                if (rec == nullptr) {
                    check.require(events.count == 0, at + " no events");
                    continue;
                }
                ++next;
                const Json& ev = (*rec)["ev"];
                check.require(static_cast<std::size_t>(events.count) == ev.size(), at + " event count");
                for (std::size_t e = 0; e < ev.size() && e < static_cast<std::size_t>(events.count); ++e) {
                    const biped::SwingEvent& got = events.items[e];
                    check.require(ev[e]["kind"].get<std::string>() == kindName(got.kind), at + " event kind");
                    check.require(got.cut == ev[e]["cut"].get<bool>(), at + " event cut");
                    if (got.kind != biped::SwingEvent::Kind::End) {
                        check.near(got.c, ev[e]["c"], at + " event charge");
                        check.require(got.two == (number(ev[e]["two"]) != 0), at + " event two");
                    }
                    if (got.kind == biped::SwingEvent::Kind::Contact) {
                        check.near(got.f, ev[e]["f"], at + " contact fraction");
                    }
                }
                if (!has(*rec, "st")) {
                    continue;
                }
                const Json& st = (*rec)["st"];
                check.require(st["ph"].get<std::string>() == phaseName(state.phase), at + " phase");
                const bool tapIn = state.phase == biped::SwingPhase::Strike && !state.active &&
                                   state.t < state.strike.D + state.strike.Tc &&
                                   (number(st["z"]) < 1 || previousZ < 1);
                if (tapIn) {
                    check.require(state.z >= previousZ && state.z <= 1, at + " continuous grip entry");
                    check.near(state.w, state.z * state.z * (3 - 2 * state.z), at + " grip weight");
                } else {
                    check.near(state.w, st["w"], at + " w");
                    check.near(state.z, st["z"], at + " z");
                }
                check.near(state.c, st["c"], at + " c");
                check.near(state.k, st["k"], at + " k");
                check.near(state.tw, st["tw"], at + " tw");
                check.near(state.aim, st["aim"], at + " aim");
                check.near(state.aimV, st["aimV"], at + " aimV");
                check.near(state.t, st["t"], at + " t");
                check.near(state.frame, st["frame"], at + " frame aim");
                check.near(state.strike.D, st["D"], at + " D");
                check.require(state.active == st["active"].get<bool>(), at + " active");
                check.require(state.airK.has_value() == !st["airK"].is_null(), at + " airK given");
                if (state.airK && !st["airK"].is_null()) {
                    check.near(*state.airK, st["airK"], at + " airK");
                }
                check.require(state.movK.has_value() == !st["movK"].is_null(), at + " movK given");
                if (state.movK && !st["movK"].is_null()) {
                    check.near(*state.movK, st["movK"], at + " movK");
                }
                check.require(state.Q.has_value() == !st["Q"].is_null(), at + " Q given");
                if (state.Q && !st["Q"].is_null()) {
                    compareQuantities(check, *state.Q, st["Q"], at + " Q");
                }
                check.require(state.spin0.has_value() == !st["spin0"].is_null(), at + " spin0 given");
                if (state.spin0 && !st["spin0"].is_null()) {
                    check.near(*state.spin0, st["spin0"], at + " spin0");
                }
                if (st.contains("plan")) {
                    comparePlan(check, state.strike, st["plan"], at + " plan");
                }
                if (!tapIn) {
                    comparePoseSplit(check, arm, body, pose, (*rec)["pose"], at,
                                     state.w > 0 && state.frame > 0 && state.tw < 0.999);
                }
                const biped::Solved r = biped::solve(body, pose, options);
                const std::optional<biped::SwingBat> bat = biped::swingBat(body, swing, r);
                check.require(bat.has_value(), at + " bat");
                const Json& jb = (*rec)["bat"];
                if (bat && !tapIn) {
                    arm.near(bat->knob, jb["knob"], at + " bat knob");
                    arm.near(bat->grip, jb["grip"], at + " bat grip");
                    arm.near(bat->cop, jb["cop"], at + " bat cop");
                    arm.near(bat->tip, jb["tip"], at + " bat tip");
                    arm.near(bat->dir, jb["dir"], at + " bat dir");
                    arm.near(bat->hit0, jb["hit0"], at + " bat hit0");
                }
                const Json dg = has(*rec, "diag") ? (*rec)["diag"] : Json();
                check.require(state.drawn.has_value() == !dg.is_null(), at + " drawn given");
                if (state.drawn && !dg.is_null()) {
                    check.near(state.drawn->G, dg["G"], at + " G");
                    check.near(state.drawn->d, dg["d"], at + " d");
                    check.near(state.drawn->C, dg["C"], at + " C");
                    arm.near(state.drawn->vR, dg["vR"], at + " vR");
                    check.require(state.drawn->vL.has_value() == !dg["vL"].is_null(), at + " vL given");
                    if (state.drawn->vL && !dg["vL"].is_null()) {
                        arm.near(*state.drawn->vL, dg["vL"], at + " vL");
                    }
                }
                const Json fr = !dg.is_null() ? dg["fr"] : has(*rec, "frame") ? (*rec)["frame"] : Json();
                check.require(state.bodyFrame.has_value() == !fr.is_null(), at + " frame given");
                if (state.bodyFrame && !fr.is_null()) {
                    const biped::SwingFrame want = readFrame(fr);
                    check.near(state.bodyFrame->C0, fr["C0"], at + " frame C0");
                    check.near(state.bodyFrame->Rh, fr["Rh"], at + " frame Rh");
                    check.near(state.bodyFrame->S, fr["S"], at + " frame S");
                    check.near(state.bodyFrame->standK, fr["standK"], at + " frame standK");
                    (void)want;
                }
                const Json pv = has(*rec, "prev") ? (*rec)["prev"] : Json();
                check.require(state.prev.R.has_value() == !pv.is_null(), at + " arm memory given");
                if (state.prev.R && !pv.is_null()) {
                    arm.near(state.prev.R->phi, pv["R"][0], at + " memory R phi");
                    arm.near(state.prev.R->sig, pv["R"][1], at + " memory R sig");
                    check.require(state.prev.L.has_value() == !pv["L"].is_null(), at + " memory L given");
                    if (state.prev.L && !pv["L"].is_null()) {
                        arm.near(state.prev.L->phi, pv["L"][0], at + " memory L phi");
                        arm.near(state.prev.L->sig, pv["L"][1], at + " memory L sig");
                    }
                    check.near(*state.prev.G, pv["G"], at + " memory G");
                    check.near(state.prev.d, pv["d"], at + " memory d");
                }
                if (has(*rec, "planBat") && state.bodyFrame) {
                    const Json& pb = (*rec)["planBat"];
                    const biped::SwingBatPlan plan =
                        biped::swingPlanBat(body, swing, state.strike, state.t, *state.bodyFrame);
                    check.near(plan.a, pb["a"], at + " planned a");
                    check.near(plan.b, pb["b"], at + " planned b");
                    check.near(plan.cop, pb["cop"], at + " planned cop");
                    check.near(plan.knob, pb["knob"], at + " planned knob");
                    check.near(plan.dir, pb["dir"], at + " planned dir");
                    check.require(plan.active == pb["active"].get<bool>(), at + " planned active");
                }
            }
        }
        check.require(next == frames.size(), name + " every recorded frame reached");
        check.equal(plannedFrames, run["plannedFrames"].get<int>(), name + " frames of the hitting part");
        arm.near(plannedWorst, run["planned"], name + " planned bat against the drawn");
    }
    const int armResult = arm.finish("engine.biped.swing (the arms' search)");
    return check.finish("engine.biped.swing") != 0 ? 1 : armResult;
}
