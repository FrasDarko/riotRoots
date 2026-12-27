// engine.platformer.curves: the speed curves, the jump curves and the climb's rhythm against values
// recorded from the animation prototype (its default profiles, every preset, and profiles of our own),
// and a few rules that hold for any profile.
#include "prkos/motion/platformer/model.hpp"
#include "reference.hpp"

#include <algorithm>
#include <cmath>
#include <optional>
#include <string>

using namespace prkos::platformer;
using prkos::math::UnitCurveHandles;
using reference::Json;
using reference::number;

namespace {
UnitCurveHandles handles(const Json& j) {
    return {number(j[0]), number(j[1]), number(j[2]), number(j[3])};
}
void nearHandles(reference::Check& check, const UnitCurveHandles& actual, const Json& expected,
                 const std::string& what) {
    for (std::size_t i = 0; i < 4; ++i) {
        check.near(actual[i], expected[i], what + "[" + std::to_string(i) + "]");
    }
}
std::optional<double> optionalNumber(const Json& j) {
    return j.is_null() ? std::nullopt : std::optional<double>(number(j));
}

// ---- the speed curves
SpeedProfile speedProfile(const Json& j) {
    return {number(j["ta"]), number(j["td"]), handles(j["a"]), handles(j["d"])};
}
SpeedProfiles speedProfiles(const Json& j) {
    return {speedProfile(j["run"]), speedProfile(j["walk"])};
}
void nearSpeedProfile(reference::Check& check, const SpeedProfile& actual, const Json& expected,
                      const std::string& what) {
    check.near(actual.riseSeconds, expected["ta"], what + " rise time");
    check.near(actual.stopSeconds, expected["td"], what + " stop time");
    nearHandles(check, actual.rise, expected["a"], what + " rise");
    nearHandles(check, actual.stop, expected["d"], what + " stop");
}
void speedRun(reference::Check& check, const Json& run, GaitSpeeds speeds) {
    const std::string name = "speed run '" + run["name"].get<std::string>() + "'";
    const SpeedCurves curves(speedProfiles(run["prof"]));
    const double dt = number(run["dt"]);
    double v = number(run["v0"]);
    SpeedPoint point;
    std::size_t i = 0;
    for (const auto& seg : run["segs"]) {
        for (int k = 0; k < seg[0].get<int>(); ++k, ++i) {
            v = curves.step(v, number(seg[1]), dt, speeds, seg[2].get<bool>(), point);
            const Json& out = run["out"][i];
            const std::string at = name + " step " + std::to_string(i);
            check.near(v, out[0], at + " speed");
            check.equal(point.gait == Gait::Walk, out[1].get<int>() == 1, at + " gait");
            check.near(static_cast<int>(point.part), out[2], at + " part");
            check.near(point.u, out[3], at + " u");
            check.near(point.speed, out[4], at + " unsigned speed");
        }
    }
    const auto live = curves.chartPoint(point, 0.3);
    check.equal(live.has_value(), !run["live"].is_null(), name + " has a live point");
    if (live && !run["live"].is_null()) {
        check.near(live->seconds, run["live"][0], name + " live time");
        check.near(live->speed / unitsPerMetre, run["live"][1], name + " live speed");
    }
}
void checkSpeed(reference::Check& check, const Json& doc) {
    const GaitSpeeds speeds{number(doc["speeds"]["run"]), number(doc["speeds"]["walk"])};
    const SpeedProfiles defaults;
    nearSpeedProfile(check, defaults.run, doc["defaults"]["run"], "default run");
    nearSpeedProfile(check, defaults.walk, doc["defaults"]["walk"], "default walk");
    for (const auto& c : doc["expCurves"]) {
        nearHandles(check, exponentialCurve(number(c["k"]), false), c["rising"], "exponential rise");
        nearHandles(check, exponentialCurve(number(c["k"]), true), c["falling"], "exponential fall");
    }
    for (const auto& run : doc["runs"]) {
        speedRun(check, run, speeds);
    }
    const auto presets = speedCurvePresets();
    check.equal(presets.size() == doc["presets"].size(), true, "as many speed presets as the prototype");
    for (std::size_t i = 0; i < presets.size() && i < doc["presets"].size(); ++i) {
        const Json& p = doc["presets"][i];
        const std::string key = p["key"].get<std::string>();
        check.require(presets[i].key == key && presets[i].label == p["label"].get<std::string>() &&
                          presets[i].title == p["title"].get<std::string>(),
                      "speed preset " + key + " is named as the prototype's");
        nearHandles(check, presets[i].rising, p["rising"], "speed preset " + key + " rising");
        nearHandles(check, presets[i].falling, p["falling"], "speed preset " + key + " falling");
        speedRun(check, p["run"], speeds);
    }
}

// ---- the jump curves
JumpProfile jumpProfile(const Json& j) {
    return {number(j["k"]), number(j["tu"]), number(j["tf"]), handles(j["a"]), handles(j["d"])};
}
JumpProfiles jumpProfiles(const Json& j, double stature) {
    return {jumpProfile(j["jump"]), jumpProfile(j["double"]), stature};
}
JumpKind kindOf(const Json& j) {
    return j.get<std::string>() == "double" ? JumpKind::Double : JumpKind::Jump;
}
// [phase, u, rate, base, scale, H, Ha, h, cut, vEnd]
void nearJumpState(reference::Check& check, const JumpState& J, const Json& s, std::size_t first,
                   const std::string& at) {
    check.near(static_cast<int>(J.phase), s[first], at + " phase");
    check.near(J.u, s[first + 1], at + " u");
    check.near(J.rate, s[first + 2], at + " rate");
    check.near(J.base, s[first + 3], at + " base");
    check.near(J.scale, s[first + 4], at + " scale");
    check.near(J.fullHeight, s[first + 5], at + " full height");
    check.near(J.apexHeight, s[first + 6], at + " apex height");
    check.near(J.height, s[first + 7], at + " height");
    check.equal(J.released, s[first + 8].get<int>() == 1, at + " released");
    check.near(J.endSpeed, s[first + 9], at + " end speed");
}
void jumpRun(reference::Check& check, const Json& run, double stature) {
    const std::string name = "jump run '" + run["name"].get<std::string>() + "'";
    const JumpCurves curves(jumpProfiles(run["prof"], stature));
    const double dt = number(run["dt"]);
    const auto releaseStep = optionalNumber(run["releaseStep"]);
    const auto bumpStep = optionalNumber(run["bumpStep"]);
    JumpState J = curves.start(kindOf(run["kind"]));
    nearJumpState(check, J, run["start"], 0, name + " start");
    std::size_t nextLive = 0;
    for (int i = 0; i < run["steps"].get<int>(); ++i) {
        const std::string at = name + " step " + std::to_string(i);
        if (releaseStep && i >= *releaseStep) {
            curves.release(J, number(run["c"]));
        }
        const auto vy = curves.verticalSpeed(J, dt);
        if (bumpStep && i == *bumpStep) {
            curves.bump(J);
        }
        const Json& out = run["out"][static_cast<std::size_t>(i)];
        check.equal(vy.has_value(), !out[0].is_null(), at + " follows the curve");
        if (vy && !out[0].is_null()) {
            check.near(*vy, out[0], at + " vertical speed");
        }
        nearJumpState(check, J, out, 1, at);
        if (nextLive < run["live"].size() && run["live"][nextLive][0].get<int>() == i) {
            const Json& expected = run["live"][nextLive++][1];
            const auto live = curves.chartPoint(J);
            check.equal(live.has_value(), !expected.is_null(), at + " has a live point");
            if (live && !expected.is_null()) {
                check.near(live->seconds, expected[0], at + " live time");
                check.near(live->heightMetres, expected[1], at + " live height");
            }
        }
    }
}
void jumpFlights(reference::Check& check, const Json& flights, const JumpCurves& curves,
                 const std::string& what) {
    for (const auto& f : flights) {
        const auto releaseAt = optionalNumber(f["releaseAt"]);
        const JumpFlight flight =
            curves.simulate(kindOf(f["kind"]), releaseAt, f["c"].is_null() ? 1 : number(f["c"]));
        const std::string at =
            what + " flight " + f["kind"].get<std::string>() + " released " + f["releaseAt"].dump();
        check.near(flight.apexMetres, f["apex"], at + " apex");
        check.near(flight.landingSpeed, f["vLand"], at + " landing speed");
        check.near(flight.seconds, f["t"], at + " time");
        check.equal(flight.samples.size() == f["n"].get<std::size_t>(), true, at + " sample count");
        std::size_t k = 0;
        for (std::size_t i = 0; i < flight.samples.size() && k < f["pts"].size(); ++i) {
            if (i % 10 == 0 || i + 1 == flight.samples.size()) {
                check.near(flight.samples[i].seconds, f["pts"][k][0], at + " sample time");
                check.near(flight.samples[i].heightMetres, f["pts"][k][1], at + " sample height");
                ++k;
            }
        }
        check.equal(k == f["pts"].size(), true, at + " samples all compared");
    }
}
void checkJump(reference::Check& check, const Json& doc) {
    const double stature = number(doc["stature"]);
    const JumpProfiles defaults;
    check.near(defaults.statureMetres, stature, "default stature");
    for (const auto& [key, kind] :
         {std::pair{"jump", JumpKind::Jump}, std::pair{"double", JumpKind::Double}}) {
        const Json& p = doc["defaults"][key];
        const JumpProfile& mine = defaults.of(kind);
        check.near(mine.heightStatures, p["k"], std::string("default ") + key + " height factor");
        check.near(mine.riseSeconds, p["tu"], std::string("default ") + key + " rise time");
        check.near(mine.fallSeconds, p["tf"], std::string("default ") + key + " fall time");
        nearHandles(check, mine.rise, p["a"], std::string("default ") + key + " rise");
        nearHandles(check, mine.fall, p["d"], std::string("default ") + key + " fall");
        check.near(defaults.heightMetres(kind), p["h"], std::string("default ") + key + " height");
    }
    for (const auto& run : doc["runs"]) {
        jumpRun(check, run, stature);
    }
    jumpFlights(check, doc["flights"], JumpCurves(), "default");
    jumpFlights(check, doc["other"]["flights"], JumpCurves(jumpProfiles(doc["other"]["prof"], stature)),
                "other");

    const auto presets = jumpCurvePresets();
    check.equal(presets.size() == doc["presets"].size(), true, "as many jump presets as the prototype");
    for (std::size_t i = 0; i < presets.size() && i < doc["presets"].size(); ++i) {
        const Json& p = doc["presets"][i];
        const std::string key = p["key"].get<std::string>();
        check.require(presets[i].key == key && presets[i].label == p["label"].get<std::string>() &&
                          presets[i].title == p["title"].get<std::string>(),
                      "jump preset " + key + " is named as the prototype's");
        nearHandles(check, presets[i].rising, p["rising"], "jump preset " + key + " rising");
        nearHandles(check, presets[i].falling, p["falling"], "jump preset " + key + " falling");
        JumpProfiles profiles;
        profiles.jump.rise = profiles.doubleJump.rise = presets[i].rising;
        profiles.jump.fall = profiles.doubleJump.fall = presets[i].falling;
        jumpFlights(check, p["flights"], JumpCurves(profiles), "preset " + key);
        jumpRun(check, p["run"], stature);
    }

    const JumpSummary summary = jumpSummary(Model{});
    const Json& s = doc["summary"];
    check.near(summary.tapApexMetres, s["tap"], "summary: tap");
    check.near(summary.heldApexMetres, s["hold"], "summary: held");
    check.near(summary.doubleApexMetres, s["double"], "summary: double");
    check.near(summary.landingDropMetres, s["eJ"], "summary: the landing's drop");
    check.near(summary.doubleLandingDropMetres, s["eD"], "summary: the double jump's drop");
    check.equal(summary.landingRolls, s["rollJ"].get<bool>(), "summary: the landing rolls");
    check.equal(summary.doubleLandingRolls, s["rollD"].get<bool>(),
                "summary: the double jump's landing rolls");
}

// Rules of the jump law that hold whatever the prototype's numbers: the parabola is the ballistic jump,
// and a release leaves the share of the speed asked for.
void checkJumpRules(reference::Check& check) {
    JumpProfiles profiles;
    const CurvePreset& parabola = jumpCurvePresets()[0];
    profiles.jump = {1.0, 0.4, 0.4, parabola.rising, parabola.falling};
    const JumpCurves curves(profiles);
    const double H = profiles.heightMetres(JumpKind::Jump);
    const JumpFlight held = curves.simulate(JumpKind::Jump, std::nullopt, 1);
    check.require(std::abs(held.apexMetres - H) < 1e-3 * H, "a parabola's apex is its height");
    check.require(std::abs(held.landingSpeed - 2 * H / 0.4) < 0.01 * 2 * H / 0.4,
                  "a parabola lands at its take-off speed, 2 H / T");
    check.require(std::abs(held.seconds - 0.8) < 1.0 / 240 + 1e-9, "a parabola's flight takes its two times");
    // Cut to half the speed at once, a ballistic jump reaches a quarter of the height.
    const JumpFlight tap = curves.simulate(JumpKind::Jump, 0.0, 0.5);
    check.require(std::abs(tap.apexMetres - H / 4) < 0.02 * H,
                  "a parabola cut to half its speed rises a quarter");

    JumpState J = curves.start(JumpKind::Jump);
    const double dt = 1.0 / 240;
    double before = 0;
    for (int i = 0; i < 20; ++i) {
        before = *curves.verticalSpeed(J, dt);
    }
    curves.release(J, 0.5);
    const double after = *curves.verticalSpeed(J, dt);
    check.require(std::abs(after / before - 0.5) < 0.03, "a release leaves the share of the speed it keeps");
    const JumpState once = J;
    curves.release(J, 0.5);
    check.require(J.rate == once.rate && J.scale == once.scale, "a second release changes nothing");

    // Pushed from outside, a jump keeps its curve and flies it that much faster down, to its end.
    JumpState own = curves.start(JumpKind::Jump);
    JumpState pushed = own;
    pushed.push = 30;
    double most = 0;
    while (const auto vy = curves.verticalSpeed(own, dt)) {
        const auto faster = curves.verticalSpeed(pushed, dt);
        most = std::max(most, faster ? std::abs(*faster - *vy - 30) : 1e9);
    }
    check.require(most < 1e-9 && !curves.verticalSpeed(pushed, dt), "a push rides on the curve");
    pushed = curves.start(JumpKind::Jump);
    pushed.push = -30;
    curves.bump(pushed);
    check.require(pushed.push == 0, "the ceiling takes a push up");
}

// ---- the climb's rhythm
// The prototype climbs steadily at every speed; ours runs up faster than `steadySpeed`.
constexpr double alwaysSteady = 1e9;
ClimbRhythmParams rhythmParams(const Json& j) {
    return {number(j["tc"]), number(j["duty"]), number(j["c"]), number(j["m"]), number(j["k"]), alwaysSteady};
}
void checkRhythm(reference::Check& check, const Json& r) {
    const std::string name = "rhythm '" + r["name"].get<std::string>() + "'";
    const ClimbRhythm rhythm(rhythmParams(r["params"]));
    check.near(rhythm.peak(), r["peak"], name + " peak");
    check.near(rhythm.trough(), r["trough"], name + " trough");
    for (const auto& a : r["at"]) {
        const double phi = number(a[0]);
        check.near(rhythm.speedShare(phi), a[1], name + " speed share");
        check.near(rhythm.push(phi), a[2], name + " push");
        check.near(rhythm.distanceShare(phi), a[3], name + " distance share");
    }
    for (const auto& a : r["ahead"]) {
        check.near(rhythm.ahead(number(a[0]), number(a[1])), a[2], name + " ahead");
    }
    for (const auto& a : r["phaseAt"]) {
        check.near(rhythm.phaseAt(number(a[0])), a[1], name + " phaseAt");
    }
    for (const auto& c : r["cycles"]) {
        const auto cycle = rhythm.cycle(number(c[0]), number(c[1]), optionalNumber(c[2]));
        check.near(cycle.lengthCm, c[3], name + " cycle length");
        check.near(cycle.frequencyHz, c[4], name + " cycle frequency");
    }
    for (const auto& p : r["peaks"]) {
        check.near(ClimbRhythm::sharpnessForPeak(rhythm.params().betweenShare, number(p[0])), p[1],
                   name + " sharpness for a peak");
    }
    for (const auto& t : r["troughs"]) {
        check.near(rhythm.betweenShareForTrough(number(t[0])), t[1], name + " share for a trough");
    }
    // The law's own rule: the mean of the speed's share over a step is 1, so the speed set is the average.
    double mean = 0;
    for (int i = 0; i < 4096; ++i) {
        mean += rhythm.speedShare((i + 0.5) / 8192) / 4096;
    }
    check.near(mean, r["mean"], name + " mean");
    check.require(std::abs(mean - 1) < 1e-9, name + ": the average speed is the speed set");
    check.require(std::abs(rhythm.distanceShare(1) - 1) < 1e-12 &&
                      std::abs(rhythm.distanceShare(0.5) - 0.5) < 1e-12,
                  name + ": a step covers half the cycle");
}
// Faster than the steady climb it is a run, with rules of its own.
void checkRun(reference::Check& check) {
    const ClimbRhythm rhythm;
    const double steady = rhythm.params().steadySpeed, average = 7;
    check.require(rhythm.pushShare(steady) == 1 && rhythm.pushShare(2.5 * steady) == 0,
                  "the whole push in a steady climb, none in a run");
    double before = 1;
    for (double speed = .25; speed <= 12; speed += .25) {
        const auto cycle = rhythm.cycle(speed, average, std::nullopt);
        const std::string at = "at " + std::to_string(speed) + " m/s ";
        check.require(std::abs(cycle.lengthCm * cycle.frequencyHz - speed * 100) < 1e-9,
                      at + "the steps cover the way");
        check.require(speed > steady ? cycle.duty < before : cycle.duty == rhythm.params().duty,
                      at + "the feet stand for less of a faster run");
        before = cycle.duty;
        constexpr double room = 60; // cm: a stance covers no more than the leg reaches
        const auto near = rhythm.cycle(speed, average, room);
        const double push = rhythm.pushShare(speed);
        const double covers = near.duty + (rhythm.ahead(0, near.duty) - near.duty) * push;
        check.require(covers * near.lengthCm < room - 16 + 1e-6, at + "a foot stands within the leg's reach");
        check.require(near.lengthCm <= cycle.lengthCm && near.duty <= cycle.duty,
                      at + "for a short leg the steps get no longer");
    }
}
void checkClimb(reference::Check& check, const Json& doc) {
    const ClimbRhythmParams defaults;
    const Json& d = doc["defaults"];
    // (the cycle's time is our own: the climb is a sprint, not two steps a second)
    check.require(defaults.cycleSeconds < number(d["tc"]), "she climbs faster than the prototype");
    check.near(defaults.duty, d["duty"], "default duty");
    check.near(defaults.pushPhase, d["c"], "default push phase");
    check.near(defaults.betweenShare, d["m"], "default share between pushes");
    check.near(defaults.sharpness, d["k"], "default sharpness");
    for (const auto& r : doc["rhythms"]) {
        checkRhythm(check, r);
    }
    checkRun(check);
    const auto presets = climbRhythmPresets();
    check.equal(presets.size() == doc["presets"].size(), true, "as many rhythm presets as the prototype");
    for (std::size_t i = 0; i < presets.size() && i < doc["presets"].size(); ++i) {
        const Json& p = doc["presets"][i];
        const std::string key = p["key"].get<std::string>();
        check.require(presets[i].key == key && presets[i].label == p["label"].get<std::string>() &&
                          presets[i].title == p["title"].get<std::string>(),
                      "rhythm preset " + key + " is named as the prototype's");
        // Applied onto other values: what a preset does not set stays.
        const ClimbRhythmParams applied = presets[i].applied({1, 0.58, 0.31, 0.33, 2.7});
        const Json& expected = p["rhythm"]["params"];
        check.near(applied.cycleSeconds, expected["tc"], "preset " + key + " cycle time");
        check.near(applied.duty, expected["duty"], "preset " + key + " duty");
        check.near(applied.pushPhase, expected["c"], "preset " + key + " push phase");
        check.near(applied.betweenShare, expected["m"], "preset " + key + " share between pushes");
        check.near(applied.sharpness, expected["k"], "preset " + key + " sharpness");
        checkRhythm(check, p["rhythm"]);
    }
}
} // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: platformer_curves_tests <platformer-curves-reference.json>\n");
        return 2;
    }
    reference::Check check(argv[1], 1e-9);
    const auto& doc = check.doc();
    checkSpeed(check, doc["speed"]);
    checkJump(check, doc["jump"]);
    checkJumpRules(check);
    checkClimb(check, doc["climb"]);
    return check.finish("engine.platformer.curves");
}
