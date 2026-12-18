// engine.strike.reference: a striker swept against round targets, against the swept hits recorded from the
// animation prototype's sweepHit (the sweeps of the ballistics fixture), and the rest of the module by rules
// of its own: capsules, the depth range, when and where a contact is, the striker's velocity there, the
// normal and the closing speed, and the search over several targets.
#include "motion/reference.hpp"
#include "prkos/strike/strike.hpp"

#include <array>
#include <cmath>
#include <cstdio>
#include <string>

using namespace prkos::strike;
using prkos::math::Vec2;
using prkos::math::Vec3;
using reference::Json;
using reference::number;
using reference::vec2;
using reference::vec3;

namespace {

void checkRecordedSweeps(reference::Check& check, const Json& doc) {
    const prkos::math::ObliqueProjection view{number(doc["proj"]["px"]), number(doc["proj"]["py"]), 0};
    int hits = 0;
    for (const auto& s : doc["sweeps"]) {
        const std::string name = "sweep '" + s["name"].get<std::string>() + "'";
        Striker striker;
        striker.start = {vec3(s["e0"]["a"]), vec3(s["e0"]["b"])};
        striker.end = {vec3(s["e1"]["a"]), vec3(s["e1"]["b"])};
        striker.projection = view;
        Target target;
        target.start = vec2(s["p0"]);
        target.end = vec2(s["p1"]);
        target.radius = number(s["rad"]); // the prototype's one radius: the ball's and the bar's together
        const auto hit = firstContact(striker, target);
        check.equal(hit.has_value(), !s["hit"].is_null(), name + " hits");
        if (hit && !s["hit"].is_null()) {
            check.near(hit->targetPoint, s["hit"], name + " point");
            ++hits;
        }
    }
    check.require(hits >= 10 && hits + 10 <= static_cast<int>(doc["sweeps"].size()),
                  "sweeps: hits and misses both");
}

// A bar 10 long from (0, y) to (10, y) at depth z.
StrikerSegment bar(double y, double z = 0) {
    return {{0, y, z}, {10, y, z}};
}

void checkRules(reference::Check& check) {
    // When and where: a bar sweeping down past a still disc meets it at the third of seven instants, at
    // its middle, moving at 180 units/s, and pushes it down.
    Striker down;
    down.start = bar(-6);
    down.end = bar(12);
    down.stepSeconds = 0.1;
    down.radius = 0.5;
    Target disc{.id = 41, .start = {5, 0}, .end = {5, 0}, .radius = 0.5, .velocity = {0, -30}};
    const auto c = firstContact(down, disc);
    check.require(c.has_value(), "the bar sweeping down meets the disc");
    if (c) {
        check.equal(static_cast<int>(c->id), 41, "the contact names its target");
        check.near(c->fraction, 2.0 / 6, "the third instant");
        check.near(c->along, 0.5, "at the bar's middle");
        check.near(c->strikerPoint, Json::array({5, 0}), "the bar's point");
        check.near(c->strikerVelocity, Json::array({0, 180}), "the bar's velocity there");
        // (the two points coincide: the normal is the way the bar goes)
        check.near(c->normal, Json::array({0, 1}), "the normal");
        check.near(c->closingSpeed, 180 + 30, "the closing speed: the bar down, the disc up");
    }

    // The normal points from the striker toward the target; the closing speed is the relative velocity
    // along it.
    Striker slow;
    slow.start = bar(-1.2);
    slow.end = bar(-0.4);
    slow.stepSeconds = 0.5;
    slow.radius = 0.25;
    Target above{.id = 2, .start = {3, 0}, .end = {3, 0}, .radius = 0.5, .velocity = {0, -1}};
    if (const auto s = firstContact(slow, above)) {
        check.near(s->normal, Json::array({0, 1}), "normal toward the target");
        check.near(s->strikerVelocity, Json::array({0, 1.6}), "the slow bar's velocity");
        check.near(s->closingSpeed, 1.6 + 1, "closing: the bar down, the target up");
        check.require(s->distance <= 0.75 + 1e-12, "within the radii");
    } else {
        check.require(false, "the slow bar reaches the disc");
    }

    // A capsule: a post standing from (20, -5) to (20, 5), swept by a bar turning about its base, and missed
    // by one that stops short of it.
    Striker turning;
    turning.start = {{0, 0, 0}, {0, -25, 0}};
    turning.end = {{0, 0, 0}, {25, 0, 0}};
    turning.stepSeconds = 1.0 / 60;
    Target post{.id = 9,
                .shape = TargetShape::Capsule,
                .start = {20, -5},
                .end = {20, -5},
                .axis = {0, 10},
                .radius = 1};
    const auto p = firstContact(turning, post, 25);
    check.require(p.has_value(), "the turning bar hits the post");
    if (p) {
        check.require(p->targetPoint.x == 20 && p->targetPoint.y >= -5 && p->targetPoint.y <= 5,
                      "the contact is on the post's axis");
        check.require(p->along > 0.75, "near the bar's tip");
    }
    Striker shortBar = turning;
    shortBar.start.tip = {0, -15, 0};
    shortBar.end.tip = {15, 0, 0};
    check.require(!firstContact(shortBar, post, 25), "a shorter bar misses the post");

    // The depth range: a bar drawn over a disc hits it at any depth unless the disc asks for its own.
    const prkos::math::ObliqueProjection view{0, 0.4, 0};
    Striker back;
    back.start = bar(0, 10);
    back.end = bar(0, 10);
    back.projection = view; // drawn 4 units higher
    Target drawnUnder{.start = {5, -4}, .end = {5, -4}, .radius = 0.5};
    check.require(firstContact(back, drawnUnder).has_value(), "what the bar covers on the screen it hits");
    Target near = drawnUnder;
    near.depthMin = -5;
    near.depthMax = 5;
    check.require(!firstContact(back, near), "a target near the walk line is not hit from 10 units back");
    Target deep = drawnUnder;
    deep.depthMin = 5;
    deep.depthMax = 15;
    if (const auto d = firstContact(back, deep)) {
        check.near(d->depth, 10, "the contact's depth");
    } else {
        check.require(false, "a target at the bar's depth is hit");
    }

    // The search: every target in order, and no more than the room given.
    std::array<Target, 4> targets{{
        {.id = 1, .start = {2, 0}, .end = {2, 0}, .radius = 0.5},
        {.id = 2, .start = {5, 30}, .end = {5, 30}, .radius = 0.5}, // out of reach
        {.id = 3, .start = {8, 0}, .end = {8, 0}, .radius = 0.5},
        {.id = 4, .start = {11, 0}, .end = {9, 0}, .radius = 0.5}, // comes in from beyond the tip
    }};
    std::array<Contact, 4> found;
    const std::size_t n = findContacts(down, targets, found);
    check.equal(static_cast<int>(n), 3, "three of four targets are hit");
    if (n == 3) {
        check.equal(static_cast<int>(found[0].id), 1, "first id");
        check.equal(static_cast<int>(found[1].target), 2, "second's index");
        check.equal(static_cast<int>(found[2].id), 4, "third id");
    }
    std::array<Contact, 2> room;
    check.equal(static_cast<int>(findContacts(down, targets, room)), 2, "the search stops when full");
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: strike_tests <ballistics-reference.json>\n");
        return 2;
    }
    reference::Check check(argv[1], 1e-9);
    checkRecordedSweeps(check, check.doc());
    checkRules(check);
    return check.finish("engine.strike.reference");
}
