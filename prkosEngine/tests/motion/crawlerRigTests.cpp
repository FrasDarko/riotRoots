// engine.crawler.rig: the crawler's rig and gait against the animation prototype's (`build` and
// `gaitParams` for five machines, the gait over seventeen speeds and four settings), and the rules of
// the module's own interface that no recorded run shows: tuning is data, a state is a value, the way
// ahead keeps to its fixed array.
#include "prkos/motion/crawler/crawler.hpp"
#include "reference.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <string>

using namespace prkos::crawler;
using reference::Json;
using reference::number;

namespace {
// One unit of the world is four centimetres of the model.
constexpr double unitsPerCm = 0.25;
constexpr double floorY = 100;

Dimensions dimensionsOf(const Json& d) {
    Dimensions out;
    const auto take = [&](const char* key, double& value) {
        if (d.contains(key)) {
            value = number(d[key]);
        }
    };
    take("size", out.size);
    take("femur", out.femurCm);
    take("tibia", out.tibiaCm);
    take("coxa", out.coxaCm);
    take("bodyLen", out.bodyLengthCm);
    take("bodyWid", out.bodyWidthCm);
    take("bodyHgt", out.bodyHeightCm);
    take("mass", out.massKg);
    return out;
}

const char* kindName(GaitKind kind) {
    switch (kind) {
    case GaitKind::Crawl:
        return "crawl";
    case GaitKind::Walk:
        return "walk";
    case GaitKind::Trot:
        return "trot";
    case GaitKind::Gallop:
        return "gallop";
    }
    return "";
}

void compareRig(reference::Check& check, const Json& ref) {
    const std::string id = ref["id"].get<std::string>();
    const Rig rig = build(dimensionsOf(ref["dims"]));
    check.near(rig.size, ref["s"], id + ".size");
    check.near(rig.femurCm, ref["f"], id + ".femur");
    check.near(rig.tibiaCm, ref["t"], id + ".tibia");
    check.near(rig.coxaCm, ref["c"], id + ".coxa");
    check.near(rig.ankleCm, ref["ankle"], id + ".ankle");
    check.near(rig.bodyLengthCm, ref["L"], id + ".bodyLength");
    check.near(rig.bodyWidthCm, ref["W"], id + ".bodyWidth");
    check.near(rig.bodyHeightCm, ref["Hb"], id + ".bodyHeight");
    check.near(rig.hipOffsetCm, ref["hy"], id + ".hipOffset");
    check.near(rig.reachCm, ref["reachH"], id + ".reach");
    check.near(rig.rideHeightCm, ref["rideH"], id + ".rideHeight");
    check.near(rig.hipHeightCm, ref["hipH"], id + ".hipHeight");
    check.near(rig.kneeHeightCm, ref["kneeH"], id + ".kneeHeight");
    check.near(rig.heightCm, ref["height"], id + ".height");
    check.near(rig.widthCm, ref["width"], id + ".width");
    check.near(rig.massKg, ref["mass"], id + ".mass");
    check.near(rig.stepMaxCm, ref["stepMax"], id + ".stepMax");
    check.near(rig.cradle.centreCm, ref["cradle"]["c"], id + ".cradle.centre");
    check.near(rig.cradle.halfLengthCm, ref["cradle"]["hl"], id + ".cradle.halfLength");
    check.near(rig.cradle.halfWidthCm, ref["cradle"]["hw"], id + ".cradle.halfWidth");

    const Json& radii = ref["radii"];
    const auto pair = [&](const std::array<double, 2>& actual, const char* key) {
        check.near(actual[0], radii[key][0], id + ".radii." + key + "[0]");
        check.near(actual[1], radii[key][1], id + ".radii." + key + "[1]");
    };
    check.near(rig.radii.hip, radii["hip"], id + ".radii.hip");
    pair(rig.radii.femur, "femur");
    check.near(rig.radii.knee, radii["knee"], id + ".radii.knee");
    check.near(rig.radii.cap, radii["cap"], id + ".radii.cap");
    pair(rig.radii.sleeve, "sleeve");
    pair(rig.radii.shank, "shank");
    check.near(rig.radii.ankle, radii["ankle"], id + ".radii.ankle");
    pair(rig.radii.claw, "claw");
    check.near(rig.radii.clawLengthCm, radii["clawLen"], id + ".radii.clawLength");

    for (std::size_t i = 0; i < legCount; ++i) {
        const Json& leg = ref["legs"][i];
        const std::string at = id + "." + legName(i);
        check.require(leg["id"].get<std::string>() == legName(i),
                      at + ": the legs are in the prototype's order");
        check.equal(rig.legs[i].forward, leg["fx"].get<int>(), at + ".forward");
        check.equal(rig.legs[i].side, leg["sz"].get<int>(), at + ".side");
        check.near(rig.legs[i].hip, leg["hip"], at + ".hip");
        check.near(rig.legs[i].direction, leg["dir"], at + ".direction");
        check.near(rig.legs[i].neutral, leg["neutral"], at + ".neutral");
    }

    for (const Json& g : ref["gaits"]) {
        const double speed = number(g["v"]);
        const GaitOptions options{.swingSeconds = number(g["swing"]), .stepShare = number(g["step"])};
        const GaitParams gait = gaitParams(rig, speed, options);
        const std::string at = id + ".gait(" + std::to_string(speed) + ", " +
                               std::to_string(options.swingSeconds) + ", " +
                               std::to_string(options.stepShare) + ")";
        check.near(gait.froude, g["Fr"], at + ".froude");
        check.near(gait.trotBlend, g["k"], at + ".trotBlend");
        check.near(gait.dutyFactor, g["duty"], at + ".dutyFactor");
        check.near(gait.lag, g["lag"], at + ".lag");
        check.near(gait.strideCm, g["lam"], at + ".stride");
        check.near(gait.cycleSeconds, g["T"], at + ".cycle");
        check.near(gait.longestCycleSeconds, g["Tmax"], at + ".longestCycle");
        check.near(gait.stanceSeconds, g["Tst"], at + ".stance");
        check.near(gait.swingSeconds, g["Tsw"], at + ".swing");
        check.near(gait.restCycleSeconds, g["Trest"], at + ".restCycle");
        check.require(g["gait"].get<std::string>() == kindName(gait.kind), at + ".kind");
    }
}

// The level of the rule tests: everything below the floor is solid.
struct Floor {
    bool operator()(double, double y) const {
        return y >= floorY;
    }
};
const Floor floorLevel;

// A machine standing on the floor at x, its feet placed.
State standing(const Rig& rig, double x) {
    State state;
    place(state, x, floorY - rig.rideHeightCm * unitsPerCm);
    return state;
}

StepInput walking(double steerX) {
    StepInput input{.level = floorLevel};
    input.dtSeconds = 1.0 / 120;
    input.steerX = steerX;
    input.speed = 75;
    input.gravity = 2200;
    input.maxFallSpeed = 1100;
    return input;
}

bool samePose(const Pose& a, const Pose& b) {
    bool same = a.position.x == b.position.x && a.position.y == b.position.y && a.pitchRad == b.pitchRad &&
                a.gearTurns == b.gearTurns && a.air == b.air;
    for (std::size_t i = 0; i < legCount; ++i) {
        same = same && a.legs[i].mode == b.legs[i].mode && a.legs[i].foot.x == b.legs[i].foot.x &&
               a.legs[i].foot.y == b.legs[i].foot.y && a.legs[i].knee.x == b.legs[i].knee.x &&
               a.legs[i].knee.y == b.legs[i].knee.y;
    }
    return same;
}

// The size scales every length; tuning and dimensions are data read when the rig is built.
void checkRigRules(reference::Check& check) {
    const Rig one = build(Dimensions{});
    const Rig two = build(Dimensions{.size = 2});
    check.near(two.femurCm, 2 * one.femurCm, "size 2: the femur is twice as long");
    check.near(two.rideHeightCm, 2 * one.rideHeightCm, "size 2: it rides twice as high");
    check.near(two.widthCm, 2 * one.widthCm, "size 2: it is twice as wide");
    check.near(two.cradle.centreCm.x, 2 * one.cradle.centreCm.x, "size 2: the seat is twice as far");
    check.near(two.massKg, one.massKg, "size 2: the mass is its own dimension");

    Tuning tuning;
    tuning.stance.splayDeg = 35;
    tuning.gait.swingSeconds = 0.25;
    tuning.gait.stepMax = 0.4;
    tuning.cradle.halfWidthCm = 20;
    const Rig tuned = build(Dimensions{}, tuning);
    check.require(tuned.legs[LeftFront].direction.z < one.legs[LeftFront].direction.z - 0.1,
                  "a wider splay turns the legs further out");
    check.require(gaitParams(tuned, 0.5).swingSeconds > gaitParams(one, 0.5).swingSeconds + 0.05,
                  "a longer swing in the tuning is a longer swing in the gait");
    check.near(tuned.stepMaxCm, 0.4 * tuned.reachCm, "the longest step is the tuning's share of the reach");
    check.near(tuned.cradle.halfWidthCm, 20, "the seat is the tuning's");
    check.near(gaitParams(one, 0.5, {.swingSeconds = 0.25, .stepShare = 0.4}).cycleSeconds,
               gaitParams(tuned, 0.5).cycleSeconds, "the player's gait settings do what the tuning's do");
    check.require(gaitParams(one, 0.05).kind == GaitKind::Crawl && gaitParams(one, 4).kind == GaitKind::Trot,
                  "it crawls when slow and trots when fast");
}

// What the step promises whatever the level: standing, walking, falling, a state that is a value.
void checkStepRules(reference::Check& check) {
    const Rig rig = build(Dimensions{});

    // Standing: a second without steering leaves it carried by four feet, at its riding height.
    State state = standing(rig, 0);
    const Pose* pose = nullptr;
    for (int i = 0; i < 120; ++i) {
        pose = &step(rig, state, walking(0));
    }
    // (a foot is given where the projection draws its depth: within shearY * depth of the floor's line)
    bool allStand = true;
    for (const LegPose& leg : pose->legs) {
        allStand = allStand && leg.mode == FootMode::Stance &&
                   std::abs(leg.foot.y - floorY) < 0.4 * std::abs(leg.foot.z) + 0.1;
    }
    check.require(allStand, "standing: four feet stand on the floor");
    check.require(pose->attached && !pose->air, "standing: it is carried");
    check.require(std::abs(pose->position.x) < 0.5 && std::abs(pose->pitchRad) < 0.01,
                  "standing: it stays put");
    check.require(std::abs(floorY - pose->position.y - rig.rideHeightCm * unitsPerCm) < 4 * unitsPerCm,
                  "standing: the body is at its riding height, sagged by a few centimetres at most");

    // A step of no length changes nothing.
    const Pose before = *pose;
    StepInput still = walking(1);
    still.dtSeconds = 0;
    check.require(samePose(step(rig, state, still), before), "a step of no length returns the same pose");

    // Walking: two seconds to the right, then a state copied in mid-stride.
    for (int i = 0; i < 240; ++i) {
        pose = &step(rig, state, walking(1));
    }
    check.require(pose->position.x > 75 && pose->position.x < 150 && pose->hasWay,
                  "walking: two seconds at 75 units a second take it most of 150 units to the right");
    check.require(pose->legs[LeftFront].foot.z > pose->legs[RightFront].foot.z,
                  "walking: the left feet are the far ones (z grows away from the viewer)");

    State copy = state;
    const Pose held = state.pose;
    const prkos::math::Vec2 heldCentre = state.centre;
    Pose copied;
    for (int i = 0; i < 60; ++i) {
        copied = step(rig, copy, walking(1));
    }
    check.require(samePose(state.pose, held) && state.centre.x == heldCentre.x &&
                      state.centre.y == heldCentre.y,
                  "a copy's steps leave the state it was copied from alone");
    for (int i = 0; i < 60; ++i) {
        pose = &step(rig, state, walking(1));
    }
    check.require(samePose(*pose, copied), "a copied state walks on exactly as the original does");

    // The other way: it takes two seconds to turn its speed round, then comes back.
    const double turnedAt = pose->position.x;
    for (int i = 0; i < 360; ++i) {
        pose = &step(rig, state, walking(-1));
    }
    check.require(pose->position.x < turnedAt - 25, "walking: steering left takes it back");

    // The way ahead is a fixed array: a tuning that asks for more points gets no more than fit.
    Tuning longWay;
    longWay.way.steps = 500;
    const Rig far = build(Dimensions{}, longWay);
    State farState = standing(far, 0);
    bool fits = true;
    for (int i = 0; i < 120; ++i) {
        const Pose& p = step(far, farState, walking(1));
        fits = fits && p.wayCount <= maxWayPoints && std::isfinite(p.position.x);
    }
    check.require(fits && farState.pose.position.x > 20,
                  "a longer way ahead than the array holds is cut to it");

    // No level under it: it falls, no faster than the fastest fall.
    const auto nothing = [](double, double) { return false; };
    State falling;
    place(falling, 0, 0);
    StepInput drop{.level = nothing};
    drop.dtSeconds = 1.0 / 120;
    drop.gravity = 2200;
    drop.maxFallSpeed = 1100;
    double lastY = 0;
    double fastest = 0;
    for (int i = 0; i < 240; ++i) {
        step(rig, falling, drop);
        if (i > 0) {
            fastest = std::max(fastest, (falling.centre.y - lastY) * 120);
        }
        lastY = falling.centre.y;
    }
    check.require(falling.pose.air && !falling.pose.attached, "over nothing it falls");
    check.require(fastest > 1000 && fastest < 1100 * (1 + 1e-9), "it falls no faster than the fastest fall");
    bool feetFree = true;
    for (const LegPose& leg : falling.pose.legs) {
        feetFree = feetFree && leg.mode == FootMode::Air;
    }
    check.require(feetFree, "falling: no foot stands");
}
} // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: crawler_rig_tests <crawler-rig-reference.json>\n");
        return 2;
    }
    reference::Check check(argv[1], 1e-12);
    for (const Json& rig : check.doc()["rigs"]) {
        compareRig(check, rig);
    }
    checkRigRules(check);
    checkStepRules(check);
    return check.finish("engine.crawler.rig");
}
