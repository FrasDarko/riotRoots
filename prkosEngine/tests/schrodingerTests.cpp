// engine.schrodinger.<rule>: the physics of round bodies (prkosEngine/schrodinger).
//   impact   momentum and energy are kept; equal masses part at a right angle; one speed never closes in
//   again disc     touching, the way out, sweeps that pass no thin wall, two discs that meet, miss or part
//   stepper  the first contact in time wins, fast bodies pass nothing, bodies that do not seek are only met,
//            the same whatever the order
//   aim      a body sent off as told meets a moving target while it falls; none when it is too slow
//   steering a body comes to its place, no faster than allowed and not past it
// Usage: schrodinger_tests <rule>
#include "prkos/schrodinger/aim.hpp"
#include "prkos/schrodinger/disc.hpp"
#include "prkos/schrodinger/impact.hpp"
#include "prkos/schrodinger/steering.hpp"
#include "prkos/schrodinger/stepper.hpp"

#include <cmath>
#include <cstdio>
#include <numbers>
#include <string_view>
#include <vector>

using namespace prkos::schrodinger;
using prkos::math::Vec2;

namespace {
int failed = 0;
void require(bool ok, const char* what) {
    if (!ok) {
        ++failed;
        std::fprintf(stderr, "FAILED %s\n", what);
    }
}
bool near(double a, double b, double by = 1e-9) {
    return std::abs(a - b) <= by;
}
bool near(Vec2 a, Vec2 b, double by = 1e-9) {
    return near(a.x, b.x, by) && near(a.y, b.y, by);
}
Vec2 at(double degrees, double size = 1) {
    const double angle = degrees * std::numbers::pi / 180;
    return {std::cos(angle) * size, std::sin(angle) * size};
}
const auto nothing = [](double, double) { return false; };

void impacts() {
    for (int way = 0; way < 360; way += 15) {
        for (int other = 0; other < 360; other += 20) {
            for (int side = 0; side < 360; side += 10) {
                const Vec2 normal = at(side + 3);
                const Moving a{at(way, 9), 2}, b{at(other, 5), 3};
                const Impact after = impact(a, b, normal);
                require(near(a.velocity * a.mass + b.velocity * b.mass, after.first * 2 + after.second * 3),
                        "an impact must keep the momentum");
                require(near(2 * 81 + 3 * 25,
                             2 * dot(after.first, after.first) + 3 * dot(after.second, after.second), 1e-9),
                        "an elastic impact must keep the energy");
                require(dot(after.first - after.second, normal) >= -1e-9, "they must part");

                const Impact even = atOneSpeed(after, a, normal, 9);
                require(near(length(even.first), 9) && near(length(even.second), 9),
                        "both must have the speed asked for");
                if (dot(a.velocity - b.velocity, normal) < 0) {
                    require(dot(even.first - even.second, normal) >= -1e-9,
                            "at one speed they must part too");
                }
            }
        }
    }
    // One at rest: it goes along the normal, the other at a right angle to it, as on a billiard table.
    for (const double side : {100., 130., 170., 185., 220., 260.}) {
        const Vec2 normal = at(side); // the first comes from the left
        const Moving a{{45, 0}, 1};
        const Impact even = atOneSpeed(impact(a, {}, normal), a, normal, 45);
        require(near(even.second, normal * -45), "the struck body goes along the normal");
        require(near(dot(even.first, even.second), 0, 1e-6), "and the first at a right angle to it");
    }
    const Impact headOn = atOneSpeed(impact({{45, 0}, 1}, {}, {-1, 0}), {{45, 0}, 1}, {-1, 0}, 45);
    require(near(headOn.first, {45, 0}) && near(headOn.second, {45, 0}), "head on both go straight on");

    require(near(bounced({3, 4}, {0, -1}), {3, -4}), "a full bounce");
    require(near(bounced({3, 4}, {0, -1}, .5, .9), {2.7, -2}), "a bounce with losses");
    require(near(bounced({3, -4}, {0, -1}), {3, -4}), "no bounce on the way out");
    require(near(withSpeed({3, 4}, 10), {6, 8}) && near(withSpeed({}, 10, {0, 2}), {0, 10}) &&
                near(withSpeed({}, 10), {}),
            "a velocity at another speed");
}

void discs() {
    const auto floor = [](double, double y) { return y >= 100; };
    require(discTouches(floor, {0, 97.5}, 3) && !discTouches(floor, {0, 96.5}, 3), "touching the floor");
    require(near(wayOut(floor, {0, 98}, 3), {0, -1}, 1e-6), "the way out of the floor is up");

    const auto thin = [](double x, double) { return x >= 50 && x < 50.6; };
    const auto hit = sweepDisc(thin, {0, 0}, {400, 0}, 3);
    require(hit && hit->centre.x > 46 && hit->centre.x <= 47 && near(hit->share, hit->centre.x / 400) &&
                near(hit->normal, {-1, 0}, 1e-6),
            "a sweep must stop at a thin wall");
    require(!sweepDisc(thin, {0, 0}, {40, 0}, 3), "a sweep that ends before the wall");

    const auto meet = discsMeet({{0, 0}, {20, 0}, 1}, {{10, 0}, {0, 0}, 1});
    require(meet && near(meet->share, .4) && near(meet->normal, {-1, 0}), "two discs head on");
    const auto both = discsMeet({{0, 0}, {10, 0}, 1}, {{10, 0}, {-10, 0}, 1});
    require(both && near(both->share, .4), "two discs that come to one another");
    const auto grazing = discsMeet({{0, 0}, {20, 0}, 1}, {{10, 1}, {0, 0}, 1});
    require(grazing && near(length(grazing->normal), 1) && near(grazing->normal.y, -.5), "off centre");
    require(!discsMeet({{0, 0}, {20, 0}, 1}, {{10, 2.1}, {0, 0}, 1}), "one that passes by");
    require(!discsMeet({{0, 0}, {5, 0}, 1}, {{10, 0}, {0, 0}, 1}), "one that does not get there");
    require(!discsMeet({{0, 0}, {-5, 0}, 1}, {{1, 0}, {0, 0}, 1}), "two that overlap and part");
    require(discsMeet({{0, 0}, {5, 0}, 1}, {{1, 0}, {0, 0}, 1})->share == 0, "two that overlap and close in");
    require(!discsMeet({{3, 3}, {5, 1}, 1}, {{3, 3}, {5, 1}, 1}), "two in one place on one way");
    require(near(length(discsMeet({{3, 3}, {5, 1}, 1}, {{3, 3}, {}, 1})->normal), 1), "two in one place");

    Vec2 centre{0, 96}, velocity{10, 60};
    slideDisc(floor, centre, velocity, 3, .1);
    require(near(centre, {1, 96}) && near(velocity, {10, 0}), "it must slide along the floor");
}

void steps() {
    const auto wall = [](double x, double) { return x >= 30; };
    Stepper stepper;
    {
        // A fast one meets a waiting one before the wall behind it, and only that.
        std::vector<Body> bodies{{.position = {0, 0}, .velocity = {4000, 0}, .radius = 2},
                                 {.position = {20, 0}, .radius = 2, .seeks = false},
                                 {.position = {24.5, 0}, .radius = 2, .seeks = false}};
        const auto met = stepper.step(bodies, .01, wall);
        require(met.size() == 1 && met[0].body == 0 && met[0].other == 1 && near(met[0].normal, {-1, 0}),
                "the first in its way");
        require(near(bodies[0].position, {16, 0}) && near(bodies[0].velocity, {4000, 0}),
                "it must stop where they touch, and keep its velocity");
    }
    {
        std::vector<Body> bodies{{.position = {0, 0}, .velocity = {4000, 0}, .radius = 2},
                                 {.position = {0, 9}, .velocity = {4000, 0}, .radius = 2, .seeks = false},
                                 {.position = {0, 20}, .velocity = {10, 0}, .acceleration = {0, 100}}};
        const auto met = stepper.step(bodies, .01, wall);
        require(met.size() == 1 && met[0].withLevel() && near(met[0].normal, {-1, 0}, 1e-6) &&
                    bodies[0].position.x > 27 && bodies[0].position.x <= 28,
                "a body must stop at the level");
        require(near(bodies[1].position, {40, 9}), "one that does not seek passes the level");
        require(near(bodies[2].velocity, {10, 1}) && near(bodies[2].position, {.1, 20.01}), "a falling body");
    }
    // Two rows run into one another; whatever the order of the bodies, the same happens.
    const auto run = [&](bool turned) {
        std::vector<Body> bodies;
        for (int i = 0; i < 12; ++i) {
            const int k = turned ? 11 - i : i;
            const bool left = k % 2 == 0;
            bodies.push_back({.position = {left ? 0. : 25., k / 2 * 5. + (left ? 0. : .7)},
                              .velocity = {left ? 300. : -260., 0},
                              .radius = 2});
        }
        const Vec2 before = [&] {
            Vec2 sum{};
            for (const Body& b : bodies) {
                sum = sum + b.velocity;
            }
            return sum;
        }();
        for (int i = 0; i < 40; ++i) {
            for (const Contact& c : stepper.step(bodies, 1. / 120, nothing)) {
                Body &a = bodies[c.body], &b = bodies[std::size_t(c.other)];
                const Impact after = impact({a.velocity, a.mass}, {b.velocity, b.mass}, c.normal);
                a.velocity = after.first;
                b.velocity = after.second;
            }
        }
        Vec2 sum{};
        for (std::size_t i = 0; i < bodies.size(); ++i) {
            sum = sum + bodies[i].velocity;
            for (std::size_t j = 0; j < i; ++j) {
                require(length(bodies[i].position - bodies[j].position) > 4 - 1e-6, "two bodies overlap");
            }
        }
        require(near(sum, before, 1e-6), "many impacts must keep the momentum");
        if (turned) {
            std::vector<Body> back(bodies.rbegin(), bodies.rend());
            return back;
        }
        return bodies;
    };
    const auto one = run(false), other = run(true);
    for (std::size_t i = 0; i < one.size(); ++i) {
        require(near(one[i].position, other[i].position, 1e-6), "the order of the bodies changes the result");
        require(std::abs(one[i].velocity.y) > 1, "every one of them must have met another");
    }
}

void aims() {
    for (int way = 0; way < 360; way += 30) {
        const Vec2 from{10, 20}, target = from + at(way, 250), moving = at(way * 3 + 40, 20);
        const auto aim = aimAt(from, 1125, 75, target, moving);
        require(aim && near(length(aim->direction), 1), "a way must be found");
        if (aim) {
            const double t = aim->seconds;
            require(near(from + aim->direction * (1125 * t) + Vec2{0, 75 * t * t / 2}, target + moving * t,
                         1e-5) &&
                        near(aim->place, target + moving * t, 1e-5),
                    "on that way they must meet");
        }
    }
    require(!aimAt({0, 0}, 10, 75, {250, -250}), "too slow to get up there");
    require(!aimAt({0, 0}, 10, 0, {100, 0}, {20, 0}), "too slow for one that flees");
    require(!aimAt({3, 3}, 10, 75, {3, 3}), "it is there already");
}

void steering() {
    Vec2 place{0, 0}, velocity{};
    const Vec2 target{30, -10};
    for (int i = 0; i < 20 * 120; ++i) {
        velocity = steered(velocity, target - place, {.mostSpeed = 8}, 1. / 120);
        place = place + velocity * (1. / 120);
        require(length(velocity) <= 8 + 1e-9, "too fast");
        require(length(place) < length(target) * 1.06, "it swings far past its place");
    }
    require(near(place, target, .01), "it must arrive");
}
} // namespace

int main(int argc, char** argv) {
    const std::string_view rule = argc > 1 ? argv[1] : "";
    if (rule == "impact") {
        impacts();
    } else if (rule == "disc") {
        discs();
    } else if (rule == "stepper") {
        steps();
    } else if (rule == "aim") {
        aims();
    } else if (rule == "steering") {
        steering();
    } else {
        std::fprintf(stderr, "usage: schrodinger_tests impact|disc|stepper|aim|steering\n");
        return 2;
    }
    std::printf("engine.schrodinger.%s: %d failed\n", argv[1], failed);
    return failed ? 1 : 0;
}
