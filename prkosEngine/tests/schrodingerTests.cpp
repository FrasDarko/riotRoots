// engine.schrodinger.<rule>: the physics of round bodies (prkosEngine/schrodinger).
//   impact   momentum and energy are kept; equal masses part at a right angle; one speed never closes in
//   again disc     touching, the way out, sweeps that pass no thin wall, two discs that meet, miss or part
//   stepper  the first contact in time wins, fast bodies pass nothing, bodies that do not seek are only met,
//            the same whatever the order
//   aim      a body sent off as told meets a moving target while it falls; none when it is too slow
//   facing   the way a straight wall of cells runs, at any angle, and a rough one; the other wall of a corner
//            does not count
//   ricochet a mirror's bounce at any angle; three in a step at most; it slides past a graze and along a flat
//            floor; nothing thin is passed, no corner or narrow passage holds it; the same way every time
//   steering a body comes to its place, no faster than allowed and not past it
// Usage: schrodinger_tests <rule>
#include "prkos/schrodinger/aim.hpp"
#include "prkos/schrodinger/disc.hpp"
#include "prkos/schrodinger/impact.hpp"
#include "prkos/schrodinger/ricochet.hpp"
#include "prkos/schrodinger/steering.hpp"
#include "prkos/schrodinger/stepper.hpp"

#include <algorithm>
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

/// A level of cells half a unit wide, as a game's bitmap is: solid where `inside` holds at a cell's middle.
template <typename Inside> auto cells(Inside inside) {
    return [inside](double x, double y) {
        return inside(std::floor(x * 2) / 2 + .25, std::floor(y * 2) / 2 + .25);
    };
}
double degreesBetween(Vec2 a, Vec2 b) {
    return std::abs(std::atan2(a.x * b.y - a.y * b.x, dot(a, b))) * 180 / std::numbers::pi;
}

void facings() {
    constexpr double over = 9.4;
    double worst = 0, worstRough = 0, sum = 0;
    int count = 0;
    for (int i = 0; i < 720; ++i) {
        const double degrees = i * .5 + .13;
        const Vec2 out = at(degrees), along{-out.y, out.x}, origin = at(i * 37., .4);
        for (const double rough : {0., .6}) {
            const auto level = cells([&](double x, double y) {
                const Vec2 p = Vec2{x, y} - origin;
                const double s = dot(p, along);
                return dot(p, out) < rough * (std::sin(s * .314 + i) + .6 * std::sin(s * .73 + 2 * i));
            });
            const double lies = rough * (std::sin(i) + .6 * std::sin(2 * i));
            // (as a disc finds it: a few degrees off)
            const double off =
                degreesBetween(facing(level, origin + out * lies, at(degrees + (i % 3 - 1) * 8), over), out);
            (rough > 0 ? worstRough : worst) = std::max(rough > 0 ? worstRough : worst, off);
            sum += rough > 0 ? off : 0;
            count += rough > 0;
        }
    }
    std::printf("straight: at most %.2f degrees off; rough: %.2f, at most %.2f\n", worst, sum / count,
                worstRough);
    require(worst < 2, "a straight wall of cells must be straight at any angle");
    require(sum / count < 3 && worstRough < 7, "a rough wall must be nearly as straight as it looks");

    const auto corner = cells([](double x, double y) { return x > 100 || y > 100; });
    for (const double high : {0., 1., 3.2, 5.}) {
        require(near(facing(corner, {100, 100 - high}, {-1, 0}, over), {-1, 0}, .02),
                "a wall must stay upright beside the floor");
        require(near(facing(corner, {100 - high, 100}, {0, -1}, over), {0, -1}, .02),
                "a floor must stay level beside a wall");
    }
}

void ricochets() {
    const RicochetRules rules{.radius = 3.125};
    constexpr double step = 1. / 120;
    std::vector<Leg> legs;
    // Off a wall at any angle, met at any angle.
    for (int wall = 0; wall < 360; wall += 7) {
        const Vec2 out = at(wall + .3), along{-out.y, out.x};
        const auto level = cells([&](double x, double y) { return dot(Vec2{x, y}, out) < 0; });
        for (const double meets : {5., 20., 45., 70., 90.}) {
            const double angle = meets * std::numbers::pi / 180;
            const Vec2 velocity = (along * std::cos(angle) - out * std::sin(angle)) * 528;
            Flyer body{out * 20, velocity, 2};
            for (int i = 0; i < 120 && body.bouncesLeft == 2; ++i) {
                require(ricochet(level, rules, body, step, legs) == FlightEnd::None, "it must fly on");
            }
            require(body.bouncesLeft == 1, "it must come back from the wall");
            const Vec2 mirrored = velocity - out * (2 * dot(velocity, out));
            require(degreesBetween(body.velocity, mirrored) < 4, "as from a mirror");
            require(near(length(body.velocity), 528 * .95, 1e-6), "it keeps its share of the speed");
        }
    }

    // Along a flat floor, and a little down onto it.
    const auto floor = cells([](double, double y) { return y > 100; });
    for (const double down : {0., 2., 20.}) {
        Flyer body{{0, 96.8}, {528, down}, 6};
        const double speed = length(body.velocity);
        for (int i = 0; i < 240; ++i) {
            ricochet(floor, rules, body, step, legs);
        }
        require(body.bouncesLeft == 6 && near(length(body.velocity), speed, 1e-6) && body.position.x > 1000,
                "along a floor it uses no bounce and keeps its speed");
    }

    // Three bounces in a step, no more: a passage as wide as the disc and a little.
    const auto passage = cells([](double x, double) { return x < 0 || x > 8; });
    Flyer quick{{4, 0}, {2000, 300}, 100};
    ricochet(passage, rules, quick, step, legs);
    require(quick.bouncesLeft == 97 && std::ranges::count_if(legs, &Leg::bounced) == 3,
            "three bounces in a step");
    require(near(legs[1].start.x, 8 - 3.125, .15), "a bounce is where the surface is");

    // A closed room of one cell's thickness with a bar across, a corner of 30 degrees and a passage: nothing
    // is passed at any speed, and the same way comes out every time.
    const auto room = cells([](double x, double y) {
        const bool rim = (x > -100 && x < 200 && y > -100 && y < 100) &&
                         !(x > -99.5 && x < 199.5 && y > -99.5 && y < 99.5);
        const bool bar = std::abs(x - .577 * y - 60) < .5 && y > -60;
        const bool wedge = y > 60 && y - 60 > .577 * (x + 40);
        const bool ceiling = x > 120 && y > -60 && y < -59;
        return rim || bar || wedge || ceiling;
    });
    int flown = 0;
    for (int i = 0; i < 360; ++i) {
        const Vec2 start = {-60 + (i % 7) * 9., -40 + (i % 5) * 12.};
        Flyer body{start, at(i + .5, i % 2 ? 840 : 528), 12}, again = body;
        std::vector<Leg> others;
        FlightEnd end = FlightEnd::None;
        for (int k = 0; k < 720 && end == FlightEnd::None; ++k) {
            end = ricochet(room, rules, body, step, legs);
            const FlightEnd same = ricochet(room, rules, again, step, others);
            require(same == end && body.position == again.position && body.velocity == again.velocity,
                    "the same flight every time");
            require(body.position.x > -97 && body.position.x < 197 && body.position.y > -97 &&
                        body.position.y < 97,
                    "it must stay in the room");
            require(!discTouches(room, body.position, rules.radius - .3), "nor lie in a wall");
        }
        flown += end == FlightEnd::Met;
    }
    require(flown == 360, "a counted number of bounces must end every flight");

    const auto in = freePlace(floor, {50, 99}, 3.125, 6);
    require(in && !discTouches(floor, *in, 3.125) && in->y > 95.5, "it must be pushed out of a floor");
    require(!freePlace(floor, {50, 140}, 3.125, 6), "too deep in it there is no place");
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
    } else if (rule == "facing") {
        facings();
    } else if (rule == "ricochet") {
        ricochets();
    } else if (rule == "steering") {
        steering();
    } else {
        std::fprintf(stderr, "usage: schrodinger_tests impact|disc|stepper|aim|facing|ricochet|steering\n");
        return 2;
    }
    std::printf("engine.schrodinger.%s: %d failed\n", argv[1], failed);
    return failed ? 1 : 0;
}
