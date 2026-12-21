// engine.crawler.<set>: runs of the crawler against the same runs recorded from the animation prototype.
// A fixture holds several runs; each gives its level, machine, start and steering, the pose after every
// n-th step, every change of the discrete state (falling or carried, each leg's mode, the gait) and, about
// once a second, the prototype's whole state (a checkpoint), which the engine goes on from.
//
// The prototype is discontinuous in places: a run parts there from another that differs in its 13th
// digit, so no port can follow it to the digit through them. The place found most often is in the drive.
// It turns its velocity toward the wanted one at the braking rate when |wanted| < |velocity| and at the
// accelerating rate, half of it, otherwise; while the machine goes at the speed asked, the two sides are
// the same number but for their rounding, and when the wanted velocity then turns (a corner, an edge, a
// slope) the rounding chooses the rate. One step later the two runs' speeds differ by acceleration * dt.
// That is 30 of the 42 such places in the fixtures. In the other 12 a foot's target, or the speed along
// the way ahead, jumps in a single step between two runs that were equal to 1e-12 before it; which
// comparison in the foothold search or the way ahead decides there has not been traced.
//
// The trace script finds those places on the prototype alone: it runs every stretch again from its
// checkpoint, 24 times, with the body, its roll and velocity and the feet moved by about 1e-13, and
// records the first step where a copy is no longer the run to 1e-9 (`parts`; `tie` says whether the
// drive's choice was a tie in that step) and how far the copies' bodies then went from the run's before
// the next checkpoint (`spread` in units, `turn` in radians). The engine is compared with the prototype
// to 1e-9, and in its discrete state at every step, up to `parts`. From there to the next checkpoint it
// may be as far from the prototype's run as the prototype's own copies were, and it keeps what holds of
// any run (checkInvariants).
#include "prkos/motion/crawler/crawler.hpp"
#include "reference.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <optional>
#include <string>
#include <vector>

using namespace prkos::crawler;
using prkos::math::Vec2;
using prkos::math::Vec3;
using reference::Json;
using reference::number;

namespace {
// The trace script's level: a list of boxes, or of the part of a box where a x + b y >= c.
struct Level {
    struct Shape {
        std::array<double, 7> v{};
        bool hasPlane = false;
    };
    std::vector<Shape> shapes;

    explicit Level(const Json& list) {
        for (const Json& s : list) {
            Shape shape;
            for (std::size_t i = 0; i < s.size(); ++i) {
                shape.v[i] = number(s[i]);
            }
            shape.hasPlane = s.size() >= 7;
            shapes.push_back(shape);
        }
    }
    bool operator()(double x, double y) const {
        for (const Shape& s : shapes) {
            if (x >= s.v[0] && y >= s.v[1] && x <= s.v[2] && y <= s.v[3] &&
                (!s.hasPlane || s.v[4] * x + s.v[5] * y >= s.v[6])) {
                return true;
            }
        }
        return false;
    }
};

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

// The prototype's state at a checkpoint, as the engine's.
Vec2 vec2Of(const Json& j) {
    return {number(j[0]), number(j[1])};
}
Vec3 vec3Of(const Json& j) {
    return {number(j[0]), number(j[1]), number(j[2])};
}
prkos::math::Spring springOf(const Json& j) {
    return {number(j[0]), number(j[1])};
}
std::optional<double> maybeNumber(const Json& j) {
    return j.is_null() ? std::nullopt : std::optional<double>(number(j));
}
void loadState(const Json& s, State& st) {
    st.placed = true;
    st.centre = vec2Of(s["pb"]);
    st.fitVelocity = vec2Of(s["pv"]);
    st.driveVelocity = vec2Of(s["vC"]);
    st.fallVelocity = vec2Of(s["v"]);
    st.height = springOf(s["bh"]);
    st.roll = springOf(s["pitch"]);
    st.rollTarget = number(s["pitchT"]);
    st.swayAlong = springOf(s["sx"]);
    st.swayDepth = springOf(s["sz"]);
    st.inertia = springOf(s["ix"]);
    st.facing = springOf(s["facing"]);
    st.direction = number(s["dir"]);
    st.air = s["air"].get<bool>();
    st.offSupportSeconds = number(s["offT"]);
    st.noGripSeconds = number(s["noGrip"]);
    st.steer = vec2Of(s["steer"]);
    st.latch = s["latch"].is_null() ? std::nullopt : std::optional<int>(static_cast<int>(number(s["latch"])));
    st.keySpeed = number(s["vK"]);
    st.keyAcceleration = number(s["aK"]);
    st.letGoHeld = s["letGoHeld"].get<bool>();
    st.timeSeconds = number(s["t"]);
    st.phase = number(s["phi"]);
    st.running = s["running"].get<bool>();
    st.gearTurns = number(s["gear"]);
    st.gearRate = number(s["gearW"]);
    st.lastPosition = s["lastPos"].is_null() ? std::nullopt : std::optional<Vec3>(vec3Of(s["lastPos"]));
    st.contacts.count = 0;
    for (const Json& c : s["contacts"]) {
        st.contacts.directions[st.contacts.count++] = vec2Of(c);
    }
    st.resting = s["rest"].get<bool>();
    st.blocked = s["blocked"].get<bool>();
    st.clipped = s["clipped"].get<bool>();
    st.wantDirection = s["wantU"].is_null() ? std::nullopt : std::optional<Vec2>(vec2Of(s["wantU"]));
    st.wantedVelocity = vec2Of(s["want"]);
    st.stallSeconds = number(s["stallT"]);
    st.raiseSpeed = number(s["rv"]);
    st.bob = number(s["bob"]);
    st.bobRollRad = number(s["bobRoll"]);
    st.postureBlend = number(s["postK"]);
    st.anticipation = number(s["antic"]);
    for (std::size_t i = 0; i < legCount; ++i) {
        const Json& f = s["feet"][i];
        FootState F;
        F.mode = static_cast<FootMode>(f["mode"].get<int>());
        F.contact = vec2Of(f["q"]);
        F.position = vec3Of(f["pos"]);
        F.surfaceNormal = vec2Of(f["nq"]);
        F.ankleNormal = vec2Of(f["an"]);
        F.swingProgress = number(f["u"]);
        F.lastLiftSeconds = number(f["lastLift"]);
        F.grip = number(f["grip"]);
        F.supportWeight = number(f["w"]);
        F.airFromModel = f["fromM"].is_null() ? Vec3{} : vec3Of(f["fromM"]);
        F.airSeconds = number(f["ta"]);
        F.probing = f["probe"].get<bool>();
        F.dragged = f["drag"].get<bool>();
        F.hasSupport = !f["sp"].is_null();
        if (F.hasSupport) {
            F.supportPoint = vec2Of(f["sp"]);
            F.supportNormal = vec2Of(f["sn"]);
        }
        if (!f["from"].is_null()) {
            F.swingFrom = vec3Of(f["from"]);
            F.swingTo = vec3Of(f["to"]);
            F.normalFrom = vec2Of(f["nFrom"]);
            F.normalTo = vec2Of(f["nTo"]);
            F.aimFiltered = vec3Of(f["aimF"]);
            F.aimNormalFiltered = vec2Of(f["nAimF"]);
        }
        F.swingSeconds = number(f["T"]);
        F.lift = maybeNumber(f["H"]);
        F.liftRate = number(f["Hv"]);
        F.turnRad = maybeNumber(f["da"]);
        F.sweep = number(f["sweep"]);
        F.swingLengthCm = number(f["len"]);
        if (!f["snap"].is_null()) {
            const Json& n = f["snap"];
            F.snap = FootState::Snap{number(n["u"]), vec3Of(n["p"]), vec2Of(n["n"]), vec3Of(n["q"]),
                                     vec2Of(n["nq"])};
        }
        F.pendingPhase = maybeNumber(f["pend"]);
        F.touchdownSeconds = maybeNumber(f["td"]);
        F.touchdownSpeed = number(f["tdV"]);
        F.touchdownSpan = number(f["tdT"]);
        F.drawnModel = f["drawnM"].is_null() ? std::nullopt : std::optional<Vec3>(vec3Of(f["drawnM"]));
        st.feet[i] = F;
    }
}

// The discrete state as the trace script writes it: A or g, the four legs' modes, the gait's initial.
std::string signature(const Pose& pose) {
    std::string s(1, pose.air ? 'A' : 'g');
    for (const LegPose& leg : pose.legs) {
        s += static_cast<char>('0' + static_cast<int>(leg.mode));
    }
    s += pose.gait.kind == GaitKind::Crawl ? 'c' : pose.gait.kind == GaitKind::Walk ? 'w' : 't';
    return s;
}

void compareFrame(reference::Check& check, const Json& frame, const Pose& pose, const State& state,
                  const std::string& where) {
    check.near(pose.position, frame["pos"], where + ".pos");
    check.near(pose.pitchRad, frame["pitch"], where + ".pitch");
    check.near(pose.gearTurns, frame["gear"], where + ".gear");
    check.near(pose.speed, frame["speed"], where + ".speed");
    check.near(pose.seat, frame["seat"], where + ".seat");
    check.near(state.phase, frame["phi"], where + ".phase");
    check.equal(pose.air, frame["air"].get<int>() != 0, where + ".air");
    const int way = frame["way"].get<int>();
    check.equal(pose.hasWay, way >= 0, where + ".hasWay");
    if (pose.hasWay && way >= 0) {
        check.near(static_cast<double>(pose.wayCount), static_cast<double>(way), where + ".wayCount");
    }
    for (std::size_t i = 0; i < legCount; ++i) {
        const Json& leg = frame["legs"][i];
        const std::string at = where + "." + legName(i);
        check.near(static_cast<double>(static_cast<int>(pose.legs[i].mode)), leg["mode"], at + ".mode");
        check.near(pose.legs[i].foot, leg["foot"], at + ".foot");
        check.near(pose.legs[i].knee, leg["knee"], at + ".knee");
        check.near(pose.legs[i].contactNormal, leg["an"], at + ".normal");
        check.near(pose.legs[i].grip, leg["grip"], at + ".grip");
    }
}

// What holds in every step of every run, whatever the numbers.
void checkInvariants(reference::Check& check, const Rig& rig, const Level& level, const Pose& pose,
                     const std::string& where) {
    bool sound = std::isfinite(pose.position.x) && std::isfinite(pose.position.y) &&
                 std::isfinite(pose.pitchRad) && pose.attached != pose.air && pose.wayCount <= maxWayPoints;
    for (const LegPose& leg : pose.legs) {
        // The bones keep their lengths: the femur from the coxa's end to the knee, the tibia on to the ankle.
        const double femur = prkos::math::length(leg.knee - leg.base) / 0.25;
        const double tibia = prkos::math::length(leg.ankle - leg.knee) / 0.25;
        sound = sound && std::isfinite(leg.foot.x) && std::abs(femur - rig.femurCm) < 1e-6 &&
                std::abs(tibia - rig.tibiaCm) < 1e-6 && leg.grip > 0 && leg.grip <= 1;
    }
    if (!sound) {
        check.require(false,
                      where + ": the pose is not finite, a bone changed its length or a flag is wrong");
    }
    // The case stays out of the level: its centre is never inside it.
    if (level(pose.position.x, pose.position.y)) {
        check.require(false, where + ": the body's centre is inside the level");
    }
}

// How much of the runs was compared to the digit, and the largest distances from the prototype seen in
// the rest.
struct Drift {
    double position = 0;
    double roll = 0;
    int frames = 0;
    int exactSteps = 0;
    int looseSteps = 0;
};

// How far the engine may be from the prototype's run once the prototype has parted from itself: twice as
// far as the prototype's own copies went, or a centimetre and 0.01 rad where that is less (the copies are
// a sample of the runs there are, not all of them).
constexpr double spreadFactor = 2;
constexpr double spreadFloorUnits = 0.25;
constexpr double turnFloorRad = 0.01;

void runScenario(reference::Check& check, const Json& run, Drift& drift) {
    const std::string name = run["name"].get<std::string>();
    const Level level(run["level"]);
    const Rig rig = build(dimensionsOf(run["dims"]));
    const Json& p = run["p"];
    const double dt = number(run["dt"]);

    State state;
    place(state, number(run["start"][0]), number(run["start"][1]), number(run["start"][2]));
    StepInput input{.level = level};
    input.speed = number(p["speed"]);
    input.acceleration = number(p["acc"]);
    input.clingDeg = number(p["cling"]);
    input.swingSeconds = number(p["swing"]);
    input.stepShare = number(p["step"]);
    input.projection = {.shearX = number(p["px"]), .shearY = number(p["py"])};
    input.gravity = number(p["g"]);
    input.maxFallSpeed = number(p["maxFall"]);

    const Json& frames = run["frames"];
    const Json& events = run["events"];
    const Json& checkpoints = run["checkpoints"];
    std::size_t nextFrame = 0;
    std::size_t event = 0;
    std::size_t nextCheckpoint = 0;
    int parts = 0;          // the step from which this second of the run is no longer compared to the digit
    int stateMismatch = -1; // the first step whose discrete state differs where it must not

    input.dtSeconds = 0;
    const Pose* pose = &step(rig, state, input);
    compareFrame(check, frames[nextFrame++], *pose, state, name + "[0]");
    // With no wall grip, stop before the lip and remain supported. The original
    // traces walked the case past it and briefly fell. Exercise the entire approach
    // without restoring those overhanging poses from the checkpoints.
    if (name == "edgeNoCling" || name == "gap") {
        const double edge = number(run["level"][0][2]);
        input.dtSeconds = dt;
        for (const Json& line : run["script"]) {
            input.steerX = number(line[1]);
            input.steerY = number(line[2]);
            const auto steps = static_cast<int>(std::lround(number(line[0]) / dt));
            for (int i = 0; i < steps; ++i) {
                pose = &step(rig, state, input);
                checkInvariants(check, rig, level, *pose, name);
                check.require(!pose->air && state.centre.x < edge, name + ": keeps support before the drop");
            }
        }
        check.require(edge - state.centre.x < 0.5 * rig.bodyLengthCm * 0.25 && pose->speed < 1,
                      name + ": reaches the lip and comes to rest");
        const double stopped = state.centre.x;
        input.steerX = -1;
        for (int i = 0; i < 60; ++i) {
            pose = &step(rig, state, input);
        }
        check.require(!pose->air && state.centre.x < stopped - 5, name + ": can back away");
        return;
    }
    double spread = number(checkpoints[nextCheckpoint]["spread"]);
    double turn = number(checkpoints[nextCheckpoint]["turn"]);
    parts = checkpoints[nextCheckpoint++]["parts"].get<int>();

    int k = 0;
    for (const Json& line : run["script"]) {
        const int steps = static_cast<int>(std::lround(number(line[0]) / dt));
        input.dtSeconds = dt;
        input.steerX = number(line[1]);
        input.steerY = number(line[2]);
        input.letGo = line.size() > 3 && number(line[3]) != 0;
        input.speed = line.size() > 4 && number(line[4]) != 0 ? number(line[4]) : number(p["speed"]);
        for (int i = 0; i < steps; ++i) {
            ++k;
            pose = &step(rig, state, input);
            const std::string where = name + "[" + std::to_string(k) + "]";
            checkInvariants(check, rig, level, *pose, where);
            const bool exact = parts == 0 || k < parts;
            ++(exact ? drift.exactSteps : drift.looseSteps);
            while (event + 1 < events.size() && events[event + 1][0].get<int>() <= k) {
                ++event;
            }
            if (exact && stateMismatch < 0 && signature(*pose) != events[event][1].get<std::string>()) {
                stateMismatch = k;
            }
            if (nextFrame < frames.size() && frames[nextFrame]["k"].get<int>() == k) {
                const Json& frame = frames[nextFrame++];
                if (exact) {
                    compareFrame(check, frame, *pose, state, where);
                } else {
                    // The prototype has parted from itself here: no further from it than it is.
                    const double away = prkos::math::length(pose->position - reference::vec3(frame["pos"]));
                    const double turned = std::abs(pose->pitchRad - number(frame["pitch"]));
                    drift.position = std::max(drift.position, away);
                    drift.roll = std::max(drift.roll, turned);
                    ++drift.frames;
                    if (away > std::max(spreadFactor * spread, spreadFloorUnits) ||
                        turned > std::max(spreadFactor * turn, turnFloorRad)) {
                        check.require(false, where + ": " + std::to_string(away) + " units and " +
                                                 std::to_string(turned) +
                                                 " rad from the prototype, whose own " + "copies went " +
                                                 std::to_string(spread) + " units and " +
                                                 std::to_string(turn) + " rad from it");
                    }
                }
            }
            // On from the prototype's own state.
            if (nextCheckpoint < checkpoints.size() && checkpoints[nextCheckpoint]["k"].get<int>() == k) {
                loadState(checkpoints[nextCheckpoint]["state"], state);
                spread = number(checkpoints[nextCheckpoint]["spread"]);
                turn = number(checkpoints[nextCheckpoint]["turn"]);
                parts = checkpoints[nextCheckpoint++]["parts"].get<int>();
            }
        }
    }
    check.require(nextFrame == frames.size() && nextCheckpoint == checkpoints.size(),
                  name + ": every recorded frame and checkpoint was reached");
    check.require(stateMismatch < 0,
                  name + ": the discrete state is the prototype's at every step compared (first " +
                      "difference at step " + std::to_string(stateMismatch) + ")");
}
} // namespace

int main(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr, "usage: crawler_motion_tests <fixture.json> <test name>\n");
        return 2;
    }
    reference::Check check(argv[1], 1e-9);
    Drift drift;
    for (const Json& run : check.doc()["runs"]) {
        runScenario(check, run, drift);
    }
    std::printf(
        "%s: %d of %d steps compared to the digit; in the rest (after a step where the prototype parts "
        "from itself) %d frames, at most %.3g units and %.3g rad from the prototype\n",
        argv[2], drift.exactSteps, drift.exactSteps + drift.looseSteps, drift.frames, drift.position,
        drift.roll);
    return check.finish(argv[2]);
}
