// engine.ballistics.reference: a ball's flight, bounces, rolling and rest, its path ahead, the pitch, its
// speed off a striker and the swept hit against values recorded from the animation prototype on analytic
// levels, and the rules that tie them together (a path is the stepping; a pitch arrives).
#include "prkos/math/oblique.hpp"
#include "prkos/motion/ballistics/ball.hpp"
#include "prkos/motion/ballistics/sweptHit.hpp"
#include "reference.hpp"

#include <array>
#include <cmath>
#include <map>
#include <string>
#include <vector>

using namespace prkos::ballistics;
using prkos::math::Vec2;
using reference::Json;
using reference::number;
using reference::vec2;
using reference::vec3;

namespace {
// The trace script's analytic level: walls beside it, open above and below, boxes, and solid under a
// polyline. The arithmetic is the script's, operation for operation.
struct TestLevel {
    double width = 0;
    double height = 0;
    std::vector<std::array<double, 2>> ground;
    std::vector<std::array<double, 4>> boxes;

    TestLevel() = default;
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

BallParams paramsOf(const Json& j) {
    BallParams P;
    P.radius = number(j["r"]);
    P.gravity = number(j["g"]);
    P.restitution = number(j["e"]);
    P.surfaceLoss = number(j["mu"]);
    P.rollBelowSpeed = number(j["roll0"]);
    P.rollDeceleration = number(j["rollDec"]);
    P.stopBelowSpeed = number(j["stop"]);
    P.maxSubstep = number(j["sub"]);
    P.strikeEfficiency = number(j["q"]);
    return P;
}
Ball ballOf(const Json& start) {
    return makeBall({number(start[0]), number(start[1])}, {number(start[2]), number(start[3])});
}
// [x, y, vx, vy, rot, w, flags (1 rolling, 2 at rest), bounces, t] from index `first`.
void nearBall(reference::Check& check, const Ball& b, const Json& s, std::size_t first,
              const std::string& at) {
    check.near(b.position.x, s[first], at + " x");
    check.near(b.position.y, s[first + 1], at + " y");
    check.near(b.velocity.x, s[first + 2], at + " vx");
    check.near(b.velocity.y, s[first + 3], at + " vy");
    check.near(b.rotationRad, s[first + 4], at + " rotation");
    check.near(b.spinRadPerSecond, s[first + 5], at + " spin");
    check.equal(b.rolling, (s[first + 6].get<int>() & 1) != 0, at + " rolling");
    check.equal(b.atRest, (s[first + 6].get<int>() & 2) != 0, at + " at rest");
    check.equal(b.bounces == s[first + 7].get<int>(), true, at + " bounce count");
    check.near(b.ageSeconds, s[first + 8], at + " age");
}

void checkFlight(reference::Check& check, const Json& f, const TestLevel& solid) {
    const std::string name = "flight '" + f["name"].get<std::string>() + "'";
    const BallParams P = paramsOf(f["P"]);
    const double dt = number(f["dt"]);
    Ball b = ballOf(f["start"]);
    b.spinRadPerSecond = number(f["spin"]);
    std::vector<Bounce> hits;
    std::size_t nextSample = 0;
    std::size_t nextBounce = 0;
    const int steps = f["stepsDone"].get<int>();
    for (int n = 0; n < steps; ++n) {
        const std::string at = name + " step " + std::to_string(n);
        check.equal(b.atRest, false, at + " still moving");
        hits.clear();
        step(b, dt, solid, P, &hits);
        for (const Bounce& hit : hits) {
            const bool expected =
                nextBounce < f["bounces"].size() && f["bounces"][nextBounce][0].get<int>() == n;
            check.equal(expected, true, at + " a bounce was recorded");
            if (expected) {
                const Json& e = f["bounces"][nextBounce++];
                check.near(hit.point.x, e[1], at + " bounce x");
                check.near(hit.point.y, e[2], at + " bounce y");
                check.near(hit.speedInto, e[3], at + " bounce speed");
            }
        }
        if (nextSample < f["samples"].size() && f["samples"][nextSample][0].get<int>() == n) {
            nearBall(check, b, f["samples"][nextSample++], 1, at);
        }
    }
    nearBall(check, b, f["end"], 0, name + " end");
    check.equal(nextBounce == f["bounces"].size() && nextSample == f["samples"].size(), true,
                name + ": every record was reached");
}

void checkPath(reference::Check& check, const Json& p, const TestLevel& solid) {
    const std::string name = "path '" + p["name"].get<std::string>() + "'";
    const BallParams P = paramsOf(p["P"]);
    const Ball b = ballOf(p["start"]);
    const double T = number(p["T"]);
    const double dt = number(p["dt"]);
    const std::optional<int> maxBounces =
        p["maxB"].is_null() ? std::nullopt : std::optional<int>(p["maxB"].get<int>());
    const BallPath path = predictPath(b, T, dt, solid, P, maxBounces);
    nearBall(check, b, p["untouched"], 0, name + " leaves the ball as it was:");
    check.equal(path.points.size() == p["count"].get<std::size_t>(), true, name + " point count");
    for (const auto& q : p["pts"]) {
        const auto i = q[0].get<std::size_t>();
        if (i < path.points.size()) {
            check.near(path.points[i].x, q[1], name + " point x");
            check.near(path.points[i].y, q[2], name + " point y");
        }
    }
    check.equal(path.bounces.size() == p["bounces"].size(), true, name + " bounce count");
    for (std::size_t i = 0; i < path.bounces.size() && i < p["bounces"].size(); ++i) {
        check.near(path.bounces[i].point.x, p["bounces"][i][0], name + " bounce x");
        check.near(path.bounces[i].point.y, p["bounces"][i][1], name + " bounce y");
        check.equal(path.bounces[i].pointIndex == p["bounces"][i][2].get<int>(), true,
                    name + " bounce index");
    }
    check.equal(path.rest.has_value(), !p["rest"].is_null(), name + " comes to rest");
    if (path.rest && !p["rest"].is_null()) {
        check.near(*path.rest, p["rest"], name + " rest");
    }

    // A rule of our own: the path is exactly what stepping a copy gives.
    Ball copy = b;
    bool same = path.points.front() == copy.position;
    for (std::size_t i = 1; i < path.points.size(); ++i) {
        step(copy, dt, solid, P);
        same = same && path.points[i] == copy.position;
    }
    check.require(same, name + ": the path is the stepping");
}

void checkRest(reference::Check& check, const Json& doc, const TestLevel& floor) {
    const BallParams P = paramsOf(doc["BALL"]);
    for (const auto& s : doc["still"]) {
        Ball b = makeBall({300, 300}, {40, -10});
        b.atRest = s["rest"].get<bool>();
        std::vector<Bounce> hits;
        step(b, number(s["dt"]), floor, P, &hits);
        nearBall(check, b, s["end"], 0, "a step that does nothing");
        check.equal(hits.empty(), s["bounces"].get<int>() == 0, "a step that does nothing: no bounce");
    }
    const BallParams defaults;
    const Json& d = doc["BALL"];
    check.near(defaults.radius, d["r"], "default radius");
    check.near(defaults.gravity, d["g"], "default gravity");
    check.near(defaults.restitution, d["e"], "default restitution");
    check.near(defaults.surfaceLoss, d["mu"], "default surface loss");
    check.near(defaults.rollBelowSpeed, d["roll0"], "default rolling threshold");
    check.near(defaults.rollDeceleration, d["rollDec"], "default rolling deceleration");
    check.near(defaults.stopBelowSpeed, d["stop"], "default stopping threshold");
    check.near(defaults.maxSubstep, d["sub"], "default sub-step");
    check.near(defaults.strikeEfficiency, d["q"], "default strike efficiency");
}

void checkThrows(reference::Check& check, const Json& doc) {
    const auto open = [](double, double) { return false; };
    for (const auto& p : doc["pitches"]) {
        const Vec2 from = vec2(p["from"]);
        const Vec2 to = vec2(p["to"]);
        const double g = number(p["g"]);
        const Vec2 v = pitchVelocity(from, to, number(p["T"]), g);
        check.near(v, p["v"], "pitch velocity");
        BallParams P;
        P.radius = 12.0 / 8;
        P.gravity = g;
        Ball b = makeBall(from, v);
        for (int k = 0; k < p["steps"].get<int>(); ++k) {
            step(b, 1.0 / 120, open, P);
        }
        check.near(b.position, p["at"], "pitched ball after its time");
        // A rule of our own: the pitch arrives. Stepping (the speed first, then the place) falls g h T / 2
        // further than the parabola, h a sub-step: at most the step.
        const double allowed = g * number(p["T"]) * (1.0 / 120) / 2 + 1e-6;
        check.require(std::abs(b.position.x - to.x) < 1e-6 && b.position.y >= to.y - 1e-6 &&
                          b.position.y - to.y <= allowed,
                      "a pitch reaches its target");
    }
    for (const auto& e : doc["exits"]) {
        check.near(exitSpeed(number(e[0]), number(e[1]), number(e[2])), e[3], "exit speed");
    }
}

void checkSweeps(reference::Check& check, const Json& doc) {
    const prkos::math::ObliqueProjection view{number(doc["proj"]["px"]), number(doc["proj"]["py"]), 0};
    int hits = 0;
    for (const auto& s : doc["sweeps"]) {
        const std::string name = "sweep '" + s["name"].get<std::string>() + "'";
        const Segment before{view.project(vec3(s["e0"]["a"])), view.project(vec3(s["e0"]["b"]))};
        const Segment now{view.project(vec3(s["e1"]["a"])), view.project(vec3(s["e1"]["b"]))};
        const auto hit = sweptSegmentHit(before, now, vec2(s["p0"]), vec2(s["p1"]), number(s["rad"]));
        check.equal(hit.has_value(), !s["hit"].is_null(), name + " hits");
        if (hit && !s["hit"].is_null()) {
            check.near(*hit, s["hit"], name + " point");
            ++hits;
        }
    }
    check.require(hits >= 10 && hits + 10 <= static_cast<int>(doc["sweeps"].size()),
                  "sweeps: hits and misses both");
}
} // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: ballistics_tests <ballistics-reference.json>\n");
        return 2;
    }
    reference::Check check(argv[1], 1e-9);
    const auto& doc = check.doc();
    std::map<std::string, TestLevel> levels;
    for (const auto& [name, level] : doc["levels"].items()) {
        levels.emplace(name, TestLevel(level));
    }
    for (const auto& f : doc["flights"]) {
        checkFlight(check, f, levels.at(f["level"].get<std::string>()));
    }
    for (const auto& p : doc["paths"]) {
        checkPath(check, p, levels.at(p["level"].get<std::string>()));
    }
    checkRest(check, doc, levels.at("floor"));
    checkThrows(check, doc);
    checkSweeps(check, doc);
    return check.finish("engine.ballistics.reference");
}
