// engine.platformer.ground and engine.platformer.slopes: the body's step against runs recorded from the
// animation prototype's physics on analytic levels. A fixture gives each run's level (a ground polyline
// and boxes), the keys held at every step and the phase the climb took over; the test replays them and
// compares the body's discrete state after every step and its numbers at the sampled steps.
#include "prkos/motion/platformer/step.hpp"
#include "reference.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

using namespace prkos::platformer;
using reference::Json;
using reference::number;

namespace {
// The trace script's analytic level: walls beside it, open above and below, boxes, and solid under a
// polyline. The arithmetic is the script's, operation for operation.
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
    LevelBounds bounds() const {
        return {0, 0, width, height};
    }
};

// The body's discrete state packed as the trace script packs the prototype's.
std::uint32_t bitsOf(const Body& p) {
    const auto& jc = p.jump;
    const auto& cn = p.aerialStarted;
    const auto bit = [](bool on, int shift) { return on ? std::uint32_t{1} << shift : std::uint32_t{0}; };
    const std::uint32_t phase = !jc                                   ? 0u
                                : jc->phase == JumpState::Phase::Rise ? 0u
                                : jc->phase == JumpState::Phase::Fall ? 1u
                                                                      : 2u;
    return bit(p.onGround, 0) | bit(p.facing > 0, 1) | bit(p.wallSliding, 2) | bit(p.crouching, 3) |
           bit(p.crouchAsked, 4) | bit(p.steepWallAhead, 5) | bit(p.slopeFlight, 6) |
           bit(p.leftSlopeAtSpeed, 7) | bit(p.climb.has_value(), 8) | bit(p.climb && p.climb->side > 0, 9) |
           bit(p.slide.has_value(), 10) | bit(p.slide && p.slide->side > 0, 11) |
           bit(p.aerialDirection != 0, 12) | bit(cn.has_value(), 13) | bit(cn && cn->backward, 14) |
           bit(jc.has_value(), 15) | (static_cast<std::uint32_t>(p.jumpsMade) << 16) |
           (static_cast<std::uint32_t>(p.wall + 1) << 18) |
           (static_cast<std::uint32_t>(p.lastWallSide + 1) << 20) | (phase << 22) |
           bit(jc && jc->kind == JumpKind::Double, 24) | bit(jc && jc->released, 25) |
           bit(p.aerialDirection > 0, 26) | bit(cn && cn->direction > 0, 27) |
           (static_cast<std::uint32_t>(p.wallJumpCount & 7) << 28);
}

void nearOptional(reference::Check& check, const std::optional<double>& actual, const Json& expected,
                  const std::string& what) {
    check.equal(actual.has_value(), !expected.is_null(), what + " is set");
    if (actual && !expected.is_null()) {
        check.near(*actual, expected, what);
    }
}

// A sample: [step, x y vx vy coyote buf lock wallCoy cartBuf vyG slideH cphi ckA cang cbase croom croomT
// climbAng slideAng slideAlong jc.u jc.rate jc.base jc.scale jc.H jc.Ha jc.h jc.vEnd speed.gait speed.kind
// speed.u speed.v].
void compareSample(reference::Check& check, const Body& p, const Json& s, const std::string& at) {
    const auto opt = [](bool has, double v) { return has ? std::optional<double>(v) : std::nullopt; };
    check.near(p.position.x, s[1], at + " x");
    check.near(p.position.y, s[2], at + " y");
    check.near(p.velocity.x, s[3], at + " vx");
    check.near(p.velocity.y, s[4], at + " vy");
    check.near(p.coyoteSeconds, s[5], at + " coyote");
    check.near(p.jumpBufferSeconds, s[6], at + " jump buffer");
    // (the lock after a wall jump and the wall's coyote time, s[7] and s[8], are the prototype's alone)
    check.near(p.aerialBufferSeconds, s[9], at + " aerial buffer");
    check.near(p.groundDescentSpeed, s[10], at + " ground descent speed");
    check.near(p.slideEntrySpeed, s[11], at + " slide entry speed");
    check.near(p.climbPhase, s[12], at + " climb phase");
    check.near(p.climbShare, s[13], at + " climb share");
    nearOptional(check, p.climbBaseSpeed, s[15], at + " climb base speed");
    // (what the climbing pose reported back, s[14], s[16] and s[17], is the prototype's alone)
    nearOptional(check, opt(p.climb.has_value(), p.climb ? p.climb->angleDeg : 0), s[18],
                 at + " climb angle");
    nearOptional(check, opt(p.slide.has_value(), p.slide ? p.slide->angleDeg : 0), s[19],
                 at + " slide angle");
    nearOptional(check, opt(p.slide.has_value(), p.slide ? p.slide->speedAlong : 0), s[20],
                 at + " slide speed");
    const JumpState jc = p.jump.value_or(JumpState{});
    const bool j = p.jump.has_value();
    nearOptional(check, opt(j, jc.u), s[21], at + " jump u");
    nearOptional(check, opt(j, jc.rate), s[22], at + " jump rate");
    nearOptional(check, opt(j, jc.base), s[23], at + " jump base");
    nearOptional(check, opt(j, jc.scale), s[24], at + " jump scale");
    nearOptional(check, opt(j, jc.fullHeight), s[25], at + " jump full height");
    nearOptional(check, opt(j, jc.apexHeight), s[26], at + " jump apex height");
    nearOptional(check, opt(j, jc.height), s[27], at + " jump height");
    nearOptional(check, opt(j, jc.endSpeed), s[28], at + " jump end speed");
    check.equal(p.groundSpeedPoint.gait == Gait::Walk, s[29].get<int>() == 1, at + " speed curve gait");
    check.near(static_cast<int>(p.groundSpeedPoint.part), s[30], at + " speed curve part");
    check.near(p.groundSpeedPoint.u, s[31], at + " speed curve u");
    check.near(p.groundSpeedPoint.speed, s[32], at + " speed curve speed");
}

// Where the body is meant to part from the prototype: the step from which a run is no longer compared; the
// box's own rules go on.
//   any slope   the prototype climbs at 2 m/s where she sprints up, takes the slope of the ground at a point
//               where she takes the average, and runs off the edge of a slope again and again where she stays
//               on it: engine.platformer.hills has the rules. The runs are compared up to the slope.
//   steep-wall, too-steep, hill
//               ground steeper than is climbed is a wall too, not ground to stand on
//               (engine.platformer.faces)
//   ceiling-double, wall-slide-jump, wall-open-jump
//               a wall need not be touched to be jumped off, she faces away from the wall she slides down,
//               and no lock follows the jump (engine.platformer.wall-jump)
const std::map<std::string, int> partsFrom = {{"gentle-slope", 73},      {"climb", 39},
                                              {"climb-rhythm", 39},      {"climb-walking", 54},
                                              {"climb-hold-jump", 24},   {"climb-leave", 24},
                                              {"climb-left", 32},        {"steep-wall", 46},
                                              {"too-steep", 44},         {"slope-down-fast", 119},
                                              {"slope-down-coast", 120}, {"slope-down-slow", 224},
                                              {"slope-left-fast", 119},  {"slide-against", 44},
                                              {"slide-left", 189},       {"hill", 47},
                                              {"hill-walk-back", 47},    {"ceiling-double", 21},
                                              {"wall-slide-jump", 37},   {"wall-open-jump", 42}};

void replay(reference::Check& check, const Json& run, const Model& model, const Json& walkCycles) {
    const std::string name = run["name"].get<std::string>();
    const TestLevel solid(run["level"]);
    const Level level{solid, solid.bounds()};
    const Params& PL = model.params;
    // The walk's cycle as the prototype's gait gives it: tabulated every 0.02 m/s.
    const auto walkCycle = [&](double metresPerSecond) {
        if (walkCycles.is_null()) {
            return WalkCycle{1, 100, 0.6};
        }
        const auto index = static_cast<std::size_t>(std::floor(std::max(0.05, metresPerSecond) * 50 + 0.5));
        const Json& g = walkCycles[std::min(index, walkCycles.size() - 1)]; // (a climb here is faster)
        return WalkCycle{number(g[0]), number(g[1]), number(g[2])};
    };

    Body body;
    place(body, PL, level, {number(run["start"][0]), number(run["start"][1])});

    std::vector<int> keys;
    for (const auto& k : run["keys"]) {
        keys.insert(keys.end(), k[0].get<std::size_t>(), k[1].get<int>());
    }
    const Json& events = run["events"];
    const Json& samples = run["samples"];
    const Json& reports = run["reports"];
    const Json& climbs = run["climbs"];
    std::size_t nextEvent = 0;
    std::size_t nextSample = 0;
    std::size_t nextReport = 0;
    std::size_t nextClimb = 0;
    std::uint32_t expectedBits = 0;
    bool prevJump = false;
    bool prevAerial = false;
    const int steps = run["steps"].get<int>();
    check.equal(static_cast<int>(keys.size()) == steps, true, name + ": keys for every step");
    const auto parts = partsFrom.find(name);
    const int comparedSteps = parts == partsFrom.end() ? steps : parts->second;

    for (int i = 0; i < steps; ++i) {
        const std::string at = name + " step " + std::to_string(i);
        // The device layer: keys to an intent.
        const int k = keys[static_cast<std::size_t>(i)];
        Intent intent;
        intent.move = ((k & 2) ? 1 : 0) - ((k & 1) ? 1 : 0);
        intent.walk = (k & 8) != 0;
        intent.jumpHeld = (k & 4) != 0;
        intent.jumpPressed = intent.jumpHeld && !prevJump;
        intent.crouch = (k & 16) != 0 && (k & 64) == 0; // down, unless the bat's key is held: it aims
        const bool aerial = (k & 32) != 0;
        intent.aerialPressed = aerial && !prevAerial;
        prevJump = intent.jumpHeld;
        prevAerial = aerial;

        // The hand-over of a gait's phase, as the animation writes it after a frame. (The rest of what the
        // prototype's climbing pose reports the physics finds itself.)
        if (nextReport < reports.size() && reports[nextReport][0].get<int>() == i) {
            const Json& r = reports[nextReport++];
            if (!r[4].is_null()) {
                body.climbPhase = number(r[4]);
            }
        }

        step(body, fixedStepSeconds, intent, level, model, walkCycle);

        if (i < comparedSteps) {
            // The discrete state after every step; the time to a wall across with the cue that carries it.
            if (nextEvent < events.size() && events[nextEvent][0].get<int>() == i) {
                const Json& e = events[nextEvent++];
                expectedBits = e[1].get<std::uint32_t>();
                if (e.size() > 2) {
                    nearOptional(check, body.aerialStarted ? body.aerialStarted->wallSeconds : std::nullopt,
                                 e[2], at + " time to the wall across");
                }
            }
            const std::uint32_t bits = bitsOf(body);
            check.require(bits == expectedBits, at + ": state bits " + std::to_string(bits) + ", expected " +
                                                    std::to_string(expectedBits) + " (differing: " +
                                                    std::to_string(bits ^ expectedBits) + ")");

            if (nextSample < samples.size() && samples[nextSample][0].get<int>() == i) {
                compareSample(check, body, samples[nextSample++], at);
            }
            if (nextClimb < climbs.size() && climbs[nextClimb][0].get<int>() == i) {
                const Json& c = climbs[nextClimb++];
                const auto cycle = climbCycle(body, model, walkCycle);
                check.equal(cycle.has_value(), true, at + " climb cycle");
                if (cycle) {
                    check.near(cycle->phase, c[3], at + " cycle phase");
                    check.near(cycle->lengthCm, c[4], at + " cycle length");
                    check.near(cycle->frequencyHz, c[5], at + " cycle frequency");
                    check.near(cycle->speedMetresPerSecond, c[6], at + " cycle speed");
                    check.near(cycle->duty, c[7], at + " cycle duty");
                    check.near(cycle->climbShare, c[8], at + " cycle climb share");
                    check.near(cycle->ahead(model.climbRhythm, 0.1, 0.3), c[9], at + " cycle ahead");
                    check.near(cycle->phaseAt(model.climbRhythm, 0.4), c[10], at + " cycle phaseAt");
                    check.near(cycle->push(model.climbRhythm, 0.2), c[11], at + " cycle push");
                }
            }
        }

        // Rules of our own: the box never ends a step inside the level, nor outside its sides.
        check.require(!boxHits(solid, body.position, PL.width, body.crouching ? PL.crouchHeight : PL.height),
                      at + ": the box is clear of the level");
        check.require(body.position.x >= PL.width / 2 && body.position.x <= solid.width - PL.width / 2,
                      at + ": the box is inside the level's sides");

        // The prototype's animation cleared its cues every frame.
        body.leftSlopeAtSpeed = false;
        body.aerialStarted.reset();
    }
    check.equal(comparedSteps < steps || (nextEvent == events.size() && nextSample == samples.size() &&
                                          nextClimb == climbs.size() && nextReport == reports.size()),
                true, name + ": every record was reached");
}

// The parameters and their sliders against the prototype's tables.
void checkParams(reference::Check& check, const Json& doc) {
    const std::map<std::string, double Params::*> members = {
        {"w", &Params::width},
        {"h", &Params::height},
        {"run", &Params::runSpeed},
        {"walk", &Params::walkSpeed},
        {"accG", &Params::slopeAcceleration},
        {"accA", &Params::airAcceleration},
        {"grav", &Params::gravity},
        {"jump", &Params::ballisticJumpSpeed},
        {"maxFall", &Params::maxFallSpeed},
        {"step", &Params::stepUp},
        {"coyote", &Params::coyoteSeconds},
        {"buffer", &Params::jumpBufferSeconds},
        {"cut", &Params::releaseKeeps},
        {"wallSlide", &Params::wallSlideSpeed},
        {"wallFric", &Params::wallFriction},
        {"wallJumpX", &Params::wallJumpAwaySpeed},
        {"wallJumpY", &Params::wallJumpUpSpeed},
        {"climb", &Params::climbSpeed},
        {"climbMin", &Params::climbMinDeg},
        {"climbMax", &Params::climbMaxDeg},
        {"slideMin", &Params::slideMinDeg},
        {"slideG", &Params::slideGravityShare},
        {"slideMax", &Params::slideMaxSpeed},
        {"slideDecel", &Params::slideDeceleration},
        {"slideRoll", &Params::slideRollSpeed},
        {"leaveH", &Params::leaveSlopeHeight},
        {"rollH", &Params::rollFromDropMetres},
        {"cartH", &Params::aerialHeight},
        {"cartV", &Params::aerialMinSpeed},
        {"crouchH", &Params::crouchHeight},
        {"crouchV", &Params::crouchSpeed},
        {"crouchDecel", &Params::crouchDeceleration},
    };
    const Params defaults;
    int matched = 0;
    for (const auto& [key, value] : doc["PL"].items()) {
        const auto member = members.find(key);
        if (member == members.end()) {
            // jump2, the old double jump's take-off speed, is read by nothing in the prototype. The wall jump
            // has rules of its own (engine.platformer.wall-jump): no lock, another coyote time.
            check.require(key == "jump2" || key == "wallLock" || key == "wallCoyote",
                          "parameter " + key + " has a member");
            continue;
        }
        ++matched;
        if (key == "climb" || key == "climbMin") { // (a sprint, that begins on less steep ground)
            check.require(key == "climb" ? defaults.climbSpeed > number(value)
                                         : defaults.climbMinDeg < number(value),
                          "default of " + key + " is our own");
            continue;
        }
        check.near(defaults.*member->second, value, "default of " + key);
    }
    check.equal(matched == static_cast<int>(members.size()), true, "every member has a prototype default");

    const auto sliders = paramSliders();
    std::set<std::string_view> keys;
    for (const ParamSlider& slider : sliders) {
        check.require(!slider.key.empty() && keys.insert(slider.key).second,
                      "slider " + std::string(slider.label) + " has a key of its own");
    }
    // The prototype's sliders in its order, but the wall jump's lock; after them those of our own rules.
    std::size_t next = 0;
    for (const Json& s : doc["PHYS"]) {
        const std::string key = s[0].get<std::string>();
        if (key == "wallLock") {
            continue;
        }
        check.require(next < sliders.size(), "a slider for " + key);
        const ParamSlider& slider = sliders[next++];
        check.require(members.count(key) == 1 && members.at(key) == slider.member,
                      "slider " + key + " member");
        // "Walk (Shift)" in the prototype names its key; the engine's label does not.
        // (the climb's speed is that up the steepest slope only)
        check.require(key == "climb" || s[1].get<std::string>().rfind(std::string(slider.label), 0) == 0,
                      "slider " + key + " label");
        check.require(slider.minimum == number(s[2]) || (key == "climbMin" && slider.minimum < number(s[2])),
                      "slider " + key + " minimum");
        check.near(slider.maximum, s[3], "slider " + key + " maximum");
        check.near(slider.step, s[4], "slider " + key + " step");
        check.near(slider.unitsPerDisplayUnit, s[5], "slider " + key + " scale");
        check.require(s[6].get<std::string>() == slider.unit, "slider " + key + " unit");
    }
    for (const auto& c : doc["crouch"]) {
        check.near(crouchDepthForHeight(number(c[0])), c[1], "crouch depth for a box of " + c[0].dump());
    }
}

void checkPlace(reference::Check& check, const Json& doc, const Params& params) {
    const TestLevel solid(doc["placeLevel"]);
    const Level level{solid, solid.bounds()};
    for (const auto& c : doc["placed"]) {
        Body body;
        body.facing = -1;
        body.wallJumpCount = 3;
        place(body, params, level, {number(c["at"][0]), number(c["at"][1])});
        check.near(body.position.x, c["x"], "placed x");
        check.near(body.position.y, c["y"], "placed y");
        check.require(body.facing == -1 && body.wallJumpCount == 3,
                      "place keeps the facing and the wall jump count");
        check.require(!body.onGround && body.jumpsMade == 1 && body.velocity == prkos::math::Vec2{},
                      "a placed body is in the air and at rest");
    }
}
} // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: platformer_body_tests <platformer-*-reference.json>\n");
        return 2;
    }
    reference::Check check(argv[1], 1e-9);
    const auto& doc = check.doc();
    const Model model;
    if (doc.contains("PL")) {
        checkParams(check, doc);
        checkPlace(check, doc, model.params);
    }
    const Json none;
    const Json& walkCycles = doc.contains("walkCycle") ? doc["walkCycle"] : none;
    for (const auto& run : doc["runs"]) {
        replay(check, run, model, walkCycles);
    }
    return check.finish(doc.contains("walkCycle") ? "engine.platformer.slopes" : "engine.platformer.ground");
}
