// engine.animator.<scenario>: the animation driver against runs of the prototype's player (step() and
// animate()) on an analytic level. A fixture gives the level, the swing's settings and, per frame, the
// frame's seconds, the keys, the release delay, the look target and the swing's aim; the test replays them
// through FixedStepLoop and BipedAnimator and compares, every frame, the move, the box, the yaw, the root and
// a few joints; every few frames the whole pose; and the swing's events, contacts and the striker's sweep.
#include "prkos/motion/animator/fixedStep.hpp"
#include "prkos/motion/animator/levelProbes.hpp"
#include "reference.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

using namespace prkos;
using reference::Json;
using reference::number;

namespace {

// The trace script's analytic level, operation for operation.
struct TestLevel {
    double width = 0;
    double height = 0;
    std::vector<std::array<double, 2>> ground;
    std::vector<std::array<double, 4>> boxes;

    explicit TestLevel(const Json& j) : width(number(j["width"])), height(number(j["height"])) {
        for (const auto& p : j["ground"]) {
            ground.push_back({number(p[0]), number(p[1])});
        }
        for (const auto& b : j["boxes"]) {
            boxes.push_back({number(b[0]), number(b[1]), number(b[2]), number(b[3])});
        }
    }
    bool operator()(double x, double y) const {
        if (x < 0 || x >= width) {
            return true;
        }
        if (y < 0 || y >= height) {
            return false;
        }
        for (const auto& b : boxes) {
            if (x >= b[0] && x < b[2] && y >= b[1] && y < b[3]) {
                return true;
            }
        }
        std::size_t i = 0;
        while (i + 2 < ground.size() && x >= ground[i + 1][0]) {
            ++i;
        }
        const auto& a = ground[i];
        const auto& c = ground[i + 1];
        return y >= a[1] + (c[1] - a[1]) * (x - a[0]) / (c[0] - a[0]);
    }
};

rig::JointParams paramsOf(const biped::Body& body, const biped::Pose& pose, int bone) {
    if (pose.hasRotation(bone)) {
        return rig::quatToParams(body.bone(static_cast<biped::Bone>(bone)),
                                 pose.rotations[static_cast<std::size_t>(bone)]);
    }
    return pose.joints[static_cast<std::size_t>(bone)];
}

void nearParams(reference::Check& check, rig::JointParams v, const Json& j, std::size_t at,
                const std::string& what) {
    check.near(v.x, j[at], what + ".a");
    check.near(v.y, j[at + 1], what + ".b");
    check.near(v.z, j[at + 2], what + ".t");
}

// The arms' search (the swing's arms: coordinate descent that accepts a step only when it lowers the cost by
// more than 1e-9) can end on another side of such a decision in the two languages, a few 1e-8 deg apart: in a
// run that swings, the arms' joints and the bat's points are compared to this.
constexpr double armTolerance = 2e-4;
bool isArm(int bone) {
    return (bone >= biped::ClavicleR && bone <= biped::HandR) ||
           (bone >= biped::ClavicleL && bone <= biped::HandL);
}

void compareFull(reference::Check& check, const biped::Pose& pose, int bat, const Json& f,
                 const std::string& at, bool swings, bool overhead, bool incomingFeet) {
    check.near(pose.yawDeg, f[1], at + " yaw");
    check.near(pose.tilt, f[2], at + " tilt");
    check.near(pose.wspin, f[3], at + " wspin");
    check.near(pose.curl[0].value_or(1), f[4], at + " curl R");
    check.near(pose.curl[1].value_or(1), f[5], at + " curl L");
    check.near(pose.breath, f[6], at + " breath");
    check.near(pose.hairBend, f[7], at + " hair");
    const auto& grip = bat >= 0 ? pose.attachmentDirection[static_cast<std::size_t>(bat)] : std::nullopt;
    check.equal(grip.has_value(), !f[8].is_null(), at + " grip is set");
    if (grip && !f[8].is_null()) {
        check.near(*grip, f[8], at + " grip");
    }
    check.equal(pose.gripK.has_value(), !f[9].is_null(), at + " gripK is set");
    if (pose.gripK && !f[9].is_null()) {
        check.near(*pose.gripK, f[9], at + " gripK");
    }
    for (int b = 0; b < biped::boneCount; ++b) {
        if (swings && isArm(b)) {
            check.setTolerance(armTolerance);
        }
        const bool leg =
            (b >= biped::ThighR && b <= biped::ToesR) || (b >= biped::ThighL && b <= biped::ToesL);
        if ((overhead && (b == biped::UpperarmL || b == biped::ForearmL)) || (leg && incomingFeet)) {
            check.setTolerance(1e-9);
            continue; // continuity and support in engine.animator.action
        }
        const Json& e = f[10][static_cast<std::size_t>(b)];
        const std::string name = at + " bone " + std::to_string(b);
        const bool direct = e[0].get<int>() == 1;
        check.equal(pose.hasRotation(b), direct, name + " is a rotation");
        if (pose.hasRotation(b) == direct) {
            if (direct) {
                const math::Quat q = pose.rotations[static_cast<std::size_t>(b)];
                // (a rotation and its negative are one turn)
                const double sign =
                    q.x * number(e[1]) + q.y * number(e[2]) + q.z * number(e[3]) + q.w * number(e[4]) < 0 ? -1
                                                                                                          : 1;
                check.near(sign * q.x, e[1], name + " qx");
                check.near(sign * q.y, e[2], name + " qy");
                check.near(sign * q.z, e[3], name + " qz");
                check.near(sign * q.w, e[4], name + " qw");
            } else {
                nearParams(check, pose.joints[static_cast<std::size_t>(b)], e, 1, name);
            }
        }
        check.setTolerance(1e-9);
    }
}

// Frames in which the animation is meant to part from the prototype, and what is still compared there. The
// pelvis keeps the rule of the driver's check instead: it moves with the box, without jumps.
struct Parted {
    std::string_view run;
    std::size_t from;
    std::size_t to;
    bool body; // the move, the box and the yaw are still the prototype's
};
constexpr std::size_t toTheEnd = std::numeric_limits<std::size_t>::max();
constexpr Parted parted[] = {
    // A deliberate change of pace carries a different stride into the following move.
    // The box and controls still follow the recording (engine.animator.action).
    {"stand-walk-run-stop", 130, toTheEnd, true},
    {"fall-walk-off", 130, toTheEnd, true},
    {"walk-run-walk", 80, toTheEnd, true},
    {"turn-back", 160, toTheEnd, true},
    // A double jump does not start the first take-off's carry again (engine.biped.air.double).
    {"coyote", 41, toTheEnd, true},
    {"double-jump", 70, toTheEnd, true},
    // She faces the room as she slides down a wall, and jumps off it by the rules of
    // engine.platformer.wall-jump: from her first turn on it is another movement.
    {"wall-slide-jump", 25, toTheEnd, false},
    {"wall-open-jump", 42, toTheEnd, false},
    {"wall-aerial-back", 25, toTheEnd, false},
    {"swing-cut-wall", 25, toTheEnd, false},
    // Up any slope she runs, by the average of the ground (engine.platformer.hills, engine.animator.action,
    // game.layered.slopes): the prototype climbs at a fifth of her speed from the moment it is near.
    {"climb-walk", 44, toTheEnd, false},
    {"climb-run", 47, toTheEnd, false},
    {"climb-left", 52, toTheEnd, false},
    {"climb-leave", 39, toTheEnd, false},
    {"climb-hold-jump", 29, toTheEnd, false},
    {"swing-cut-climb", 29, toTheEnd, false},
    {"hill", 41, toTheEnd, false},
    {"hill-walk-back", 41, toTheEnd, false},
    // Down one the pose follows the ground evened out by the body, from just before its edge on; the
    // prototype's pelvis sinks by 30 cm and more in one frame, and at speed it hops down the slope; and she
    // sees the ground her next step ends on, where the prototype looks a metre down and no farther.
    {"slope-down-fast", 71, toTheEnd, false},
    {"slope-down-slow", 94, toTheEnd, false},
    {"slope-left-fast", 145, toTheEnd, false},
    {"slide-left", 145, toTheEnd, false},
    {"slide-against", 5, toTheEnd, false},
    // 72 degrees are not stood on (engine.platformer.faces).
    {"steep-wall", 39, toTheEnd, false},
};

void replay(reference::Check& check, const Json& run) {
    const std::string name = run["name"].get<std::string>();
    const TestLevel solid(run["level"]);
    const platformer::Level level{solid, {0, 0, solid.width, solid.height}};
    const platformer::Model model;
    biped::Body body(biped::defaultBodySpec());
    biped::Tuning tuning;
    biped::SwingTuning swingTuning;
    biped::StyleTuning styleTuning;
    // The recorded style acts on the upper-body springs only. Keep the recorded
    // spring levels here. The full action style is exercised in the transition tests.
    styleTuning.actionGain = 0;
    biped::LookTuning lookTuning;
    animator::BipedAnimator animator(body, {tuning, swingTuning, styleTuning, lookTuning});
    animator::FixedStepLoop loop;
    platformer::Body physics;
    platformer::place(physics, model.params, level, {number(run["start"][0]), number(run["start"][1])});
    loop.reset(physics);
    const int bat = body.attachment("bat");

    const Json& sw = run["swing"];
    animator::Overlay overlay;
    overlay.styleLevel = number(run["style"]);
    overlay.swing.mode = sw["mode"].get<std::string>() == "jump" ? biped::SwingTuning::Mode::Jump
                                                                 : biped::SwingTuning::Mode::Hold;
    overlay.swing.chargeSeconds = number(sw["charge"]);
    overlay.swing.speed = number(sw["speed"]);
    overlay.swing.waitSeconds = 0.45; // max(TIM.wait, TIM.waitMax)

    const Json& frames = run["frames"];
    const bool swings = !run["events"].empty();
    bool complete = true; // every frame so far was compared in full
    math::Vec2 boxBefore = physics.position;
    math::Vec3 rootBefore;
    std::size_t nextFull = 0;
    std::size_t nextEvent = 0;
    std::size_t nextContact = 0;
    std::size_t nextSweep = 0;
    bool prevJump = false;
    bool prevAerial = false;
    double climbTime = 0;
    double slideTime = 0;
    for (std::size_t i = 0; i < frames.size(); ++i) {
        const Json& fr = frames[i];
        const std::string at = name + " frame " + std::to_string(i);
        const int k = fr[1].get<int>();
        platformer::Intent intent;
        intent.move = ((k & 2) ? 1 : 0) - ((k & 1) ? 1 : 0);
        intent.walk = (k & 8) != 0;
        intent.jumpHeld = (k & 4) != 0;
        intent.jumpPressed = intent.jumpHeld && !prevJump;
        intent.crouch = (k & 16) != 0 && (k & 64) == 0;
        intent.aerialPressed = (k & 32) != 0 && !prevAerial;
        prevJump = intent.jumpHeld;
        prevAerial = (k & 32) != 0;
        overlay.swing.held = (k & 64) != 0;
        overlay.swing.aim = number(fr[5]);
        overlay.swing.delaySeconds = number(fr[2]);
        overlay.strikeFrameWanted = !fr[3].is_null();
        overlay.lookTarget.reset();
        if (!fr[3].is_null()) {
            overlay.lookTarget = math::Vec3{number(fr[3]), number(fr[4]), 0};
        }
        const animator::Frame& frame =
            loop.advance(physics, animator, level, model, number(fr[0]), intent, overlay);
        climbTime = frame.move == animator::Move::Climb ? climbTime + number(fr[0]) : 0;
        slideTime = frame.move == animator::Move::Slide ? slideTime + number(fr[0]) : 0;

        const Json& fulls = run["full"];
        const animator::StepBlend& blend = loop.blend();
        const math::Vec2 box{
            blend.previousPosition.x + (physics.position.x - blend.previousPosition.x) * blend.alpha,
            blend.previousPosition.y + (physics.position.y - blend.previousPosition.y) * blend.alpha};
        const math::Vec3 moved = frame.pose.root - rootBefore;
        const double boxMoved = std::hypot(box.x - boxBefore.x, box.y - boxBefore.y);
        rootBefore = frame.pose.root;
        boxBefore = box;
        const auto apart = std::find_if(std::begin(parted), std::end(parted), [&](const Parted& p) {
            return p.run == name && i >= p.from && i < p.to;
        });
        if (apart != std::end(parted)) {
            complete = false;
            if (apart->body) {
                const Json& c = run["compact"][i];
                check.equal(static_cast<int>(frame.move), c[0].get<int>(), at + " move");
                check.near(physics.position.x, c[1], at + " box x");
                check.near(physics.position.y, c[2], at + " box y");
                check.near(frame.yawDeg, c[3], at + " yaw");
            }
            // (300 units/s against the box and a unit a frame: the driver's own limit)
            check.require(std::hypot(moved.x, moved.y) <= boxMoved + 300 * number(fr[0]) + 1.01,
                          at + ": the pelvis moves with the box");
            check.equal(frame.restarted, false, at + " started afresh");
            if (nextFull < fulls.size() && fulls[nextFull][0].get<std::size_t>() == i) {
                ++nextFull;
            }
            continue;
        }

        // every frame: the move, the box, the yaw, the root, the pelvis and the head
        const Json& c = run["compact"][i];
        check.equal(static_cast<int>(frame.move), c[0].get<int>(), at + " move");
        check.near(physics.position.x, c[1], at + " box x");
        check.near(physics.position.y, c[2], at + " box y");
        check.near(frame.yawDeg, c[3], at + " yaw");
        check.near(frame.exertion, c[4], at + " exertion");
        const bool enteringTap = name == "swing-tap-stand" && i >= 33 && i < 37;
        const bool turning = name == "climb-leave" && slideTime > 0 && slideTime < 0.14;
        if (enteringTap || turning) {
            check.require(std::hypot(moved.x, moved.y) <= boxMoved + 300 * number(fr[0]) + 1.01,
                          at + ": the pelvis moves with the box");
        } else {
            check.near(frame.pose.root.x, c[5], at + " root x");
            check.near(frame.pose.root.y, c[6], at + " root y");
            check.near(frame.pose.root.z, c[7], at + " root z");
        }
        if (!enteringTap) {
            nearParams(check, paramsOf(body, frame.pose, biped::Pelvis), c, 9, at + " pelvis");
            nearParams(check, paramsOf(body, frame.pose, biped::Head), c, 12, at + " head");
        }
        check.near(frame.pose.spin, c[8], at + " spin");

        // every few frames (and at a change of move) the whole pose
        if (nextFull < fulls.size() && fulls[nextFull][0].get<std::size_t>() == i) {
            const auto& swing = animator.swingState();
            const bool freeArm = swing.frame > 0 && swing.w > 0 && swing.tw < 0.999;
            const bool incomingFeet = (climbTime > 0 && climbTime <= tuning.slope.enterT) || turning;
            if (!enteringTap) {
                compareFull(check, frame.pose, bat, fulls[nextFull], at, swings, freeArm, incomingFeet);
            }
            ++nextFull;
        }

        // the swing's events of this frame
        const Json none = Json::array();
        const Json& events = run["events"];
        const Json& expectedEvents = nextEvent < events.size() && events[nextEvent][0].get<std::size_t>() == i
                                         ? events[nextEvent++][1]
                                         : none;
        check.equal(frame.swingEvents.count, static_cast<int>(expectedEvents.size()), at + " event count");
        for (std::size_t e = 0;
             e < expectedEvents.size() && e < static_cast<std::size_t>(frame.swingEvents.count); ++e) {
            const Json& x = expectedEvents[e];
            const biped::SwingEvent& ev = frame.swingEvents.items[e];
            const std::string kind = x[0].get<std::string>();
            check.equal(kind == "strike"    ? biped::SwingEvent::Kind::Strike == ev.kind
                        : kind == "contact" ? biped::SwingEvent::Kind::Contact == ev.kind
                                            : biped::SwingEvent::Kind::End == ev.kind,
                        true, at + " event kind " + kind);
            if (!x[1].is_null()) {
                check.near(ev.c, x[1], at + " event charge");
                check.equal(ev.two, x[2].get<int>() == 1, at + " event two-handed");
            }
            if (!x[3].is_null()) {
                check.near(ev.f, x[3], at + " event fraction");
            }
            if (kind == "end") {
                check.equal(ev.cut, x[4].get<int>() == 1, at + " event cut");
            }
        }

        // the contact, where the centre of percussion was
        const Json& contacts = run["contacts"];
        const bool expectContact =
            nextContact < contacts.size() && contacts[nextContact][0].get<std::size_t>() == i;
        check.equal(frame.swingContact.has_value(), expectContact, at + " contact");
        if (expectContact) {
            const Json& x = contacts[nextContact++];
            check.setTolerance(swings ? armTolerance : 1e-9);
            if (frame.swingContact) {
                check.near(frame.swingContact->at, x[1], at + " contact at");
                check.near(frame.swingContact->direction, x[2], at + " contact direction");
                check.near(frame.swingContact->speed, x[3][0], at + " contact speed");
                check.near(frame.swingContact->charge, x[3][1], at + " contact charge");
                check.equal(frame.swingContact->twoHanded, x[3][2].get<int>() == 1,
                            at + " contact two-handed");
            }
        }

        // the striker's sweep while the hitting part is on
        const Json& sweeps = run["sweeps"];
        const bool expectSweep = nextSweep < sweeps.size() && sweeps[nextSweep][0].get<std::size_t>() == i;
        check.equal(frame.sweep.valid, expectSweep, at + " sweep");
        if (expectSweep) {
            const Json& x = sweeps[nextSweep++];
            check.setTolerance(swings ? armTolerance : 1e-9);
            if (frame.sweep.valid) {
                check.near(frame.sweep.previous[0], x[1], at + " sweep start before");
                check.near(frame.sweep.previous[1], x[2], at + " sweep tip before");
                check.near(frame.sweep.current[0], x[3], at + " sweep start");
                check.near(frame.sweep.current[1], x[4], at + " sweep tip");
                check.near(frame.sweep.speed, x[5][0], at + " sweep speed");
            }
            check.setTolerance(1e-9);
        }
    }
    check.equal(!complete || (nextFull == run["full"].size() && nextEvent == run["events"].size() &&
                              nextContact == run["contacts"].size() && nextSweep == run["sweeps"].size()),
                true, name + ": every record was reached");
}

// The level's questions built from a solid query, against the prototype's.
void probes(reference::Check& check, const Json& doc) {
    int level = 0;
    for (const auto& l : doc["probes"]) {
        const TestLevel solid(l["level"]);
        const animator::SurfaceProbe ground{solid, 16, 24};
        const animator::SurfaceProbe surface{solid, 40, 40};
        const animator::SurfaceProbe deep{solid, 16, 160};
        const animator::SmoothProbe smooth{solid, 2, 60, 60};
        const auto compare = [&](const std::optional<double>& actual, const Json& expected,
                                 const std::string& what) {
            check.equal(actual.has_value(), !expected.is_null(), what + " is set");
            if (actual && !expected.is_null()) {
                check.near(*actual, expected, what);
            }
        };
        std::size_t n = 0;
        for (const auto& p : l["points"]) {
            const std::string at = "level " + std::to_string(level) + " point " + std::to_string(n++);
            const double x = number(p[0]);
            const double y = number(p[1]);
            compare(ground(x, y), p[2], at + " ground");
            compare(surface(x, y), p[3], at + " surface");
            compare(deep(x, y), p[4], at + " deep surface");
            compare(smooth(x, y), p[5], at + " smooth surface");
        }
        ++level;
    }
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: animator_tests <animator-*.json>\n");
        return 2;
    }
    reference::Check check(argv[1], 1e-9);
    if (check.doc().contains("probes")) {
        probes(check, check.doc());
    } else {
        replay(check, check.doc()["run"]);
    }
    return check.finish("engine.animator");
}
