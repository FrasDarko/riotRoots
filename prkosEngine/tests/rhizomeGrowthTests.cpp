// One tip on small surfaces: its clock and its debt, its states, its choices, its goal, and what it does when
// the world under it changes.
#include "prkos/rhizome/growth.hpp"
#include "prkos/rhizome/sense.hpp"
#include "rhizomeBodies.hpp"
#include "testing/allocations.hpp"
#include "testing/require.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>

using namespace prkos::rhizome;
using prkos::testing::allocations;
using prkos::testing::Count;

namespace {
constexpr double pi = std::numbers::pi, height = 1.75, rate = .25 * height;

bool near(double a, double b, double tolerance) {
    return std::abs(a - b) <= tolerance;
}
bool near(Vec3 a, Vec3 b, double tolerance) {
    return length(a - b) <= tolerance;
}
std::shared_ptr<const Shape> plate(double width, double depth) {
    ShapeBuilder b;
    b.plane({{0, 0, 0}, {1, 0, 0}, {0, 0, 1}}, {{{0, 0}, {width, 0}, {width, depth}, {0, depth}}},
            {Role::Floor, u"plate"});
    return b.finish();
}
void run(Growth& growth, const Surfaces& surfaces, double seconds) {
    for (int k = 0; k < int(std::lround(seconds / growth.rules().tickS)); ++k) {
        growth.tick(surfaces);
    }
}
bool sameLine(const Trail& a, const Trail& b) {
    return std::ranges::equal(a.points(), b.points(), [](const TrailPoint& p, const TrailPoint& q) {
        return p.patch == q.patch && p.alongM == q.alongM && p.at.x == q.at.x && p.at.y == q.at.y &&
               p.at.z == q.at.z;
    });
}
/// Every point of the line lies on the patch it names, and the line has no holes but between two owners.
bool lies(const Growth& growth, const Surfaces& surfaces) {
    const TrailPage* last = nullptr;
    for (const auto& page : growth.trail().pages()) {
        const auto points = growth.trail().pointsOf(page);
        for (std::size_t k = 0; k < points.size(); ++k) {
            const auto found = project(surfaces.shape(page.owner), points[k].patch, points[k].at.wide(),
                                       points[k].normal.wide());
            if (!found.found || found.distanceM > .005 * height) {
                return false;
            }
            if (k > 0 && (points[k].alongM < points[k - 1].alongM ||
                          length(points[k].at.wide() - points[k - 1].at.wide()) >
                              points[k].alongM - points[k - 1].alongM + 1e-3)) {
                return false;
            }
        }
        if (last && last->owner == page.owner) {
            const auto before = growth.trail().pointsOf(*last).back().at.wide();
            if (!near(before, points.front().at.wide(), 1e-6)) {
                return false;
            }
        }
        last = &page;
    }
    return true;
}

void planting(Count& require) {
    Surfaces surfaces;
    const auto it = surfaces.add(room());
    Growth growth;
    require(growth.state() == GrowthState::Empty && growth.update(surfaces, 10) == 0 &&
                growth.trail().points().empty(),
            "nothing grows before it is planted");
    require(growth.plant(surfaces, {it, 0, 0, {1, 1}}, {1, .5, 0}) &&
                growth.state() == GrowthState::Growing && near(growth.tangent(), {1, 0, 0}, 1e-9) &&
                growth.trail().points().size() == 1,
            "a direction is laid onto the surface");
    require(growth.plant(surfaces, {it, 0, 0, {1, 1}}, {0, 1, 0}) &&
                near(length(growth.tangent()), 1, 1e-9) && near(growth.tangent().y, 0, 1e-9),
            "one that says nothing along it takes the way the surface runs");
    require(!growth.plant(surfaces, {it, 77, 0, {1, 1}}, {1, 0, 0}) &&
                growth.state() == GrowthState::InvalidSurface && growth.trail().points().empty(),
            "there is no planting on nothing");
}

void clock(Count& require) {
    Surfaces surfaces;
    const auto it = surfaces.add(room());
    const auto grown = [&](int framesPerSecond, bool looked) {
        Growth growth;
        growth.setRules({.seed = 5});
        growth.plant(surfaces, {it, 0, 0, {1, 1.5}}, {1, 0, 0});
        for (int k = 0; k < 24 * framesPerSecond; ++k) {
            growth.update(surfaces, 1. / framesPerSecond);
            if (looked) { // whoever looks on changes nothing
                (void)growth.trail().at(growth.shownM(growth.shareOfTick()));
                (void)sense(surfaces, growth.tip(), 1);
            }
        }
        return growth;
    };
    const auto slow = grown(30, false), quick = grown(120, true), usual = grown(60, true);
    require(slow.cost().ticks == 240 && usual.cost().ticks == 240 && quick.cost().ticks == 240,
            "24 seconds are 240 ticks at any frame rate");
    require(sameLine(slow.trail(), usual.trail()) && sameLine(slow.trail(), quick.trail()) &&
                slow.cost().decisions == quick.cost().decisions && slow.tip() == quick.tip(),
            "and the same line");
    require(near(slow.lengthM(), 24 * rate, 1e-6) && slow.cost().unpaid == 0 && slow.owedM() < 1e-6,
            "over a floor, a wall and a ceiling it is as long as rate times time");
    require(slow.cost().passages >= 1 && lies(slow, surfaces),
            "it went over a border and lies on the surface");
    double worst = 0;
    for (double along = 0; along < slow.lengthM(); along += .0137) {
        const auto p = slow.trail().at(along);
        worst = std::max(worst, std::abs(p.alongM - along));
    }
    require(worst < 1e-5, "any length along the line has its place");

    Growth growth;
    growth.plant(surfaces, {it, 0, 0, {1, 1}}, {1, 0, 0});
    run(growth, surfaces, 1);
    growth.pause();
    const double before = growth.lengthM();
    growth.update(surfaces, 100);
    require(growth.state() == GrowthState::Paused && growth.lengthM() == before, "paused, no time passes");
    growth.step(surfaces);
    require(growth.state() == GrowthState::Paused && near(growth.lengthM() - before, rate * .1, 1e-9),
            "a step is one tick, and paused after it");
    const auto number = growth.decision().number;
    growth.stepToDecision(surfaces);
    require(growth.state() == GrowthState::Paused && growth.decision().number == number + 1,
            "on to the next decision");
    growth.resume();
    growth.update(surfaces, 1);
    require(growth.state() == GrowthState::Growing && growth.lengthM() - before < 1.3 * rate + .1,
            "going on, it does not catch up on the pause");
}

void debt(Count& require) {
    Surfaces surfaces;
    const auto it = surfaces.add(room());
    Growth hurried;
    hurried.setRules({.rateH = 2, .tickS = .5, .substeps = 3, .seed = 9});
    hurried.plant(surfaces, {it, 0, 0, {1, 1.5}}, {1, .2, .1});
    run(hurried, surfaces, 3);
    require(hurried.cost().unpaid == 6 && hurried.owedM() > 1 &&
                near(hurried.owedM() + hurried.lengthM(), 6 * height, 1e-6),
            "more than its moves can do stays owed, and says so");
    for (int k = 0; k < 200 && hurried.payOff(surfaces) > 1e-7; ++k) {
    }
    Growth calm;
    calm.setRules({.rateH = 2, .tickS = .5, .substeps = 1000, .seed = 9});
    calm.plant(surfaces, {it, 0, 0, {1, 1.5}}, {1, .2, .1});
    run(calm, surfaces, 3);
    require(near(hurried.lengthM(), 6 * height, 1e-6) && near(calm.lengthM(), hurried.lengthM(), 1e-6) &&
                hurried.cost().passages == calm.cost().passages &&
                near(evaluate(surfaces, hurried.tip()).at, evaluate(surfaces, calm.tip()).at, 1e-5),
            "paid off, it is the line it would have been: no border was skipped");
}

void ends(Count& require) {
    Surfaces surfaces;
    const auto strip = surfaces.add(plate(.02, .02));
    Growth growth;
    growth.plant(surfaces, {strip, 0, 0, {.01, .01}}, {1, 0, 0});
    run(growth, surfaces, 1);
    require(growth.state() == GrowthState::Blocked && growth.cause() == Cause::NoWayOn &&
                growth.closed() == Closed::End && growth.owedM() == 0,
            "with no way on it stops and says at what");
    const auto cost = growth.cost();
    growth.update(surfaces, 60);
    require(growth.cost().decisions == cost.decisions && growth.cost().tried == cost.tried,
            "blocked, it does not try again and again");
    const auto elsewhere = surfaces.add(room(), {{100, 0, 0}, 0});
    growth.update(surfaces, .1);
    const auto tried = growth.cost().decisions;
    surfaces.move(elsewhere, {{101, 0, 0}, 0});
    growth.update(surfaces, .1);
    require(growth.cost().decisions == tried, "nor because something else moves");
    const auto more = surfaces.add(plate(3, 3), {{.02, 0, 0}, 0});
    const double before = growth.lengthM();
    growth.update(surfaces, .1);
    require(growth.state() == GrowthState::Growing && growth.lengthM() - before < rate * .1 + 1e-6,
            "a way on sets it going, with nothing saved up from waiting");
    run(growth, surfaces, 4);
    require(growth.tip().instance == more && growth.passages().back().portal == -1, "over to the other");

    Growth little(300);
    ShapeBuilder b;
    b.sweep(bar(0, 6, 25, .06, .06), {Role::Rib, u"bar"});
    const auto rod = surfaces.add(b.finish(), {{0, 50, 0}, 0});
    little.setRules({.rateH = 1, .axis = 0, .wrap = 1, .spiralH = .3});
    little.plant(surfaces, {rod, 0, 0, {1, 1}}, {0, .5, .5});
    const auto first = little.trail().points().front();
    run(little, surfaces, 60);
    require(little.state() == GrowthState::CapacityReached && little.cause() == Cause::NoRoom &&
                little.trail().points().front().at.x == first.at.x && little.trail().points().size() <= 300 &&
                little.trail().points().size() > 30,
            "with its memory used up it stops and keeps what it has");
    Growth measured;
    measured.setRules({.longestH = 2});
    measured.plant(surfaces, {elsewhere, 0, 0, {1, 1}}, {1, 0, 0});
    run(measured, surfaces, 20);
    require(measured.state() == GrowthState::CapacityReached && measured.cause() == Cause::LongEnough &&
                near(measured.lengthM(), 2 * height, 1e-6),
            "a longest length is kept to exactly");
}

void choosing(Count& require) {
    Surfaces surfaces;
    const auto it = surfaces.add(room());
    std::array<Growth, 2> growth;
    for (std::size_t k = 0; k < 2; ++k) {
        growth[k].setRules({.candidates = k == 0 ? 7 : 3, .seed = 21});
        growth[k].plant(surfaces, {it, 0, 0, {1, 1.5}}, {-1, 0, .2});
        bool sound = true, spread = true, bounded = true;
        std::uint64_t seen = 0;
        for (int t = 0; t < 1200 && growth[k].state() == GrowthState::Growing; ++t) {
            growth[k].tick(surfaces);
            const auto& d = growth[k].decision();
            if (d.number == seen) {
                continue;
            }
            seen = d.number;
            if (d.choice == Choice::Fan) {
                const auto& chosen = d.candidates[std::size_t(d.chosen)];
                sound &=
                    chosen.tried && (chosen.end == TraceEnd::Success || chosen.end == TraceEnd::Deferred);
                for (int c = 1; c < d.count; ++c) {
                    spread &= d.candidates[std::size_t(c)].turnRad >
                              d.candidates[std::size_t(c - 1)].turnRad + 1e-3;
                }
                bounded &= std::abs(d.turnRad) < 12.01 * pi / 180;
            }
        }
        require(sound, "a way that leads nowhere is never taken, whatever it scores");
        require(spread, "no two candidates are the same");
        require(bounded, "it turns no sharper than its rules say");
        require(growth[k].state() == GrowthState::Growing && lies(growth[k], surfaces) &&
                    near(growth[k].lengthM(), 120 * rate, 1e-5),
                "two minutes round a room");
    }
    require(!sameLine(growth[0].trail(), growth[1].trail()), "three candidates choose otherwise than seven");
    require(growth[0].cost().searches == 0, "growing freely it searches for no way");
    require(growth[0].cost().tried <= growth[0].cost().decisions * 5 / 2,
            "of the candidates about two are tried in full");

    Growth plain;
    plain.setRules({.ahead = 0, .structure = 0, .goal = 0, .organic = 0});
    plain.plant(surfaces, {it, 0, 0, {.5, 1}}, {1, 0, .1});
    run(plain, surfaces, 7);
    require(near(plain.tangent(), normalized(Vec3{1, 0, .1}), 1e-9),
            "with nothing that pulls it goes straight on");

    // Another seed, another line; the same again, the same.
    const auto line = [&](std::uint64_t seed) {
        Growth g;
        g.setRules({.seed = seed});
        g.plant(surfaces, {it, 0, 0, {1, 1.5}}, {1, 0, 0});
        run(g, surfaces, 20);
        return g;
    };
    require(sameLine(line(3).trail(), line(3).trail()) && !sameLine(line(3).trail(), line(4).trail()),
            "the seed decides the line");
}

void winding(Count& require) {
    ShapeBuilder b;
    b.sweep(bar(0, 12, 49, .06, .06), {Role::Rib, u"bar"});
    Surfaces surfaces;
    const auto it = surfaces.add(b.finish());
    const auto here = sense(surfaces, {it, 0, 0, {4, 3}}, .5);
    require(here.axis && here.closed && near(here.girthM, 2 * pi * .06, 4e-3) &&
                near(std::abs(here.axisAlong.x), 1, 1e-9) && here.axisShare > .99,
            "a bar runs along x and closes round itself");
    for (const int hand : {1, -1}) {
        Growth growth;
        growth.setRules({.rateH = .5,
                         .ahead = .1,
                         .structure = .1,
                         .wrap = .8,
                         .organic = 0,
                         .spiralH = .5,
                         .hand = hand});
        growth.plant(surfaces, {it, 0, 0, {4, 3}}, {1, 0, 0});
        run(growth, surfaces, 12);
        double turned = 0, nearest = 1, furthest = -1;
        const auto points = growth.trail().points();
        for (std::size_t k = 1; k < points.size(); ++k) {
            const auto a = points[k - 1].at.wide(), c = points[k].at.wide();
            turned += std::remainder(std::atan2(c.z, c.y) - std::atan2(a.z, a.y), 2 * pi);
            nearest = std::min(nearest, c.z);
            furthest = std::max(furthest, c.z);
        }
        require(growth.state() == GrowthState::Growing && turned * hand > 4 * 2 * pi,
                "it winds round a bar, and the hand decides which way");
        require(nearest < -.055 && furthest > .055, "before it and behind it");
        const double turns = std::abs(turned) / (2 * pi);
        const double pitch = (points.back().at.wide().x - points.front().at.wide().x) / turns;
        require(near(pitch, .5 * height, .15), "about as steeply as asked");
    }
    const auto its = surfaces.add(room(), {{0, 30, 0}, 0});
    const auto corner = sense(surfaces, {its, 0, 0, {3.8, 1.5}}, 1);
    require(corner.edge && corner.fold == 1 && near(corner.edgeM, .2, 1e-6) &&
                near(corner.edgeToward, {1, 0, 0}, 1e-6) && near(std::abs(corner.edgeAlong.z), 1, 1e-6),
            "where a floor meets a wall one stands in a corner");
    require(!sense(surfaces, {its, 0, 0, {2, 1.5}}, 1).edge, "too far from any edge");
}

void goals(Count& require) {
    Surfaces surfaces;
    const auto it = surfaces.add(room());
    const SurfaceRef from{it, 0, 0, {1, 1.5}}, to{it, 2, 0, {3, 1.5}};
    Route route;
    route.find(surfaces, to);
    require(near(route.from(surfaces, from).distanceM, 11, .15) && route.from(surfaces, from).crosses,
            "from the floor over the wall to the ceiling it is eleven metres");
    require(route.leadsThrough(surfaces, from, it, 0) && route.leadsThrough(surfaces, from, it, 1),
            "through both borders");
    for (const std::uint64_t seed : {1, 2, 3, 4, 5}) {
        Growth growth;
        growth.setRules({.rateH = 1, .seed = seed});
        growth.setGoal(surfaces, to);
        growth.plant(surfaces, from, {0, 0, -1});
        run(growth, surfaces, 60);
        require(
            growth.state() == GrowthState::Reached &&
                near(evaluate(surfaces, growth.tip()).at, evaluate(surfaces, to).at, .03 * height + 1e-6) &&
                growth.tip().patch == 2 && growth.lengthM() < 13.5 && growth.cost().searches == 1,
            "it gets there, on one search and without a great way round");
        growth.clearGoal();
        run(growth, surfaces, 2);
        require(growth.state() == GrowthState::Growing, "without the goal it grows on");
    }
    // What is near through a plate is not there.
    ShapeBuilder b;
    b.plane({{0, 0, 0}, {1, 0, 0}, {0, 0, 1}}, {{{0, 0}, {4, 0}, {4, 3}, {0, 3}}}, {Role::Floor, u"up"});
    b.plane({{0, .01, 0}, {0, 0, 1}, {1, 0, 0}}, {{{0, 0}, {3, 0}, {3, 4}, {0, 4}}},
            {Role::Ceiling, u"down"});
    const auto thin = surfaces.add(b.finish(), {{0, 40, 0}, 0});
    Growth growth;
    growth.plant(surfaces, {thin, 0, 0, {1, 1}}, {1, 0, 0});
    growth.setGoal(surfaces, {thin, 1, 0, {1, 1}});
    require(growth.state() == GrowthState::NoRoute && growth.cause() == Cause::NoRoute,
            "the other side of a thin plate is nowhere near");
    const auto searches = growth.cost().searches;
    run(growth, surfaces, 30);
    require(growth.cost().searches == searches && growth.lengthM() == 0,
            "what can not be reached is not searched for again");
    growth.setGoal(surfaces, {thin, 0, 0, {3, 1}});
    run(growth, surfaces, 30);
    require(growth.state() == GrowthState::Reached, "another goal sets it going");
}

void detours(Count& require) {
    // A floor between two ways to a second floor: two bridges, one of them nearer.
    ShapeBuilder b;
    const auto add = [&](double x0, double z0, double x1, double z1, std::uint32_t number) {
        b.plane({{x0, 0, z0}, {1, 0, 0}, {0, 0, 1}},
                {{{0, 0}, {x1 - x0, 0}, {x1 - x0, z1 - z0}, {0, z1 - z0}}},
                {Role::Floor, u"field", 0, number});
    };
    b.plane({{0, 0, 0}, {1, 0, 0}, {0, 0, 1}}, {{{0, 0}, {2, 0}, {2, 1}, {2, 2}, {2, 5}, {2, 6}, {0, 6}}},
            {Role::Floor, u"field"});
    add(2, 1, 4, 2, 1);
    add(2, 5, 4, 6, 2);
    b.plane({{4, 0, 0}, {1, 0, 0}, {0, 0, 1}}, {{{0, 0}, {2, 0}, {2, 6}, {0, 6}, {0, 5}, {0, 2}, {0, 1}}},
            {Role::Floor, u"field", 0, 3});
    b.joinCoincident();
    const auto shape = b.finish();
    require(shape->report.problems.empty() && shape->portals.size() == 4, "two fields and two bridges");
    const auto portalOf = [&](std::uint32_t p, std::uint32_t q) {
        for (std::uint32_t k = 0; k < shape->portals.size(); ++k) {
            const auto& portal = shape->portals[k];
            if ((portal.patch[0] == p && portal.patch[1] == q) ||
                (portal.patch[0] == q && portal.patch[1] == p)) {
                return k;
            }
        }
        return none;
    };
    const auto over = [](const Growth& growth) {
        std::vector<std::uint32_t> patches;
        for (const auto& passage : growth.passages()) {
            patches.push_back(passage.to);
        }
        return patches;
    };
    Surfaces surfaces;
    const auto it = surfaces.add(shape);
    const SurfaceRef from{it, 0, 0, {1, 1.5}}, to{it, 3, 0, {1, 1.5}};
    Growth growth;
    growth.setRules({.rateH = 1, .seed = 2});
    growth.setGoal(surfaces, to);
    growth.plant(surfaces, from, {1, 0, 0});
    run(growth, surfaces, 20);
    require(growth.state() == GrowthState::Reached && over(growth) == std::vector<std::uint32_t>{1, 3},
            "over the nearer bridge");
    // A way that does without the gate on the nearer one.
    Route route;
    route.find(surfaces, to);
    std::vector<Route::Stop> stops;
    route.plan(surfaces, from, stops);
    const double nearer = route.from(surfaces, from).distanceM;
    require(stops.size() >= 2 && shape->gates[stops.front().gate].portal == portalOf(0, 1) &&
                near(stops.front().at, shape->gates[stops.front().gate].at.wide(), 1e-6),
            "the plan names one gate after another");
    route.find(surfaces, to, {stops.data(), 1});
    require(route.from(surfaces, from).distanceM > nearer + 1 &&
                route.leadsThrough(surfaces, from, it, portalOf(0, 2)) &&
                !route.leadsThrough(surfaces, from, it, portalOf(0, 1)),
            "without that gate the plan leads over the other bridge");
    std::vector<Route::Stop> both{stops.front()};
    route.plan(surfaces, from, stops);
    both.push_back(stops.front());
    route.find(surfaces, to, both);
    require(!route.from(surfaces, from).reachable, "and without either there is none");
    // Shut on the way: it finds the other.
    growth.plant(surfaces, from, {0, 0, 1});
    run(growth, surfaces, .2);
    surfaces.setOpen(it, portalOf(0, 1), false);
    const auto searches = growth.cost().searches;
    run(growth, surfaces, 30);
    require(growth.state() == GrowthState::Reached && over(growth) == std::vector<std::uint32_t>{2, 3} &&
                growth.cost().searches == searches + 1,
            "that one shut, over the other, after one more search");
    surfaces.setOpen(it, portalOf(0, 2), false);
    growth.plant(surfaces, from, {0, 0, 1});
    require(growth.state() == GrowthState::NoRoute, "both shut, there is none");
    surfaces.setOpen(it, portalOf(0, 1), true);
    run(growth, surfaces, 20);
    require(growth.state() == GrowthState::Reached, "and one opened again, it goes by itself");
}

/// What lies right across a surface parts it, though it stays one patch.
void parted(Count& require) {
    ShapeBuilder b;
    const auto floor = b.plane({{0, 0, 0}, {1, 0, 0}, {0, 0, 1}}, {{{0, 0}, {6, 0}, {6, 2}, {0, 2}}},
                               {Role::Floor, u"field"});
    b.cut(floor, {{2, -.5}, {2.5, -.5}, {2.5, 1.5}, {2, 1.5}}, Closed::Unmodelled);
    b.cut(floor, {{4, -.5}, {4.5, -.5}, {4.5, 2.5}, {4, 2.5}}, Closed::Unmodelled);
    // Something to see on either side of the second.
    b.plane({{0, 0, 0}, {1, 0, 0}, {0, 1, 0}}, {{{0, 0}, {6, 0}, {6, -2}, {0, -2}}}, {Role::Wall, u"field"},
            Closed::Unmodelled);
    const auto shape = b.finish();
    Surfaces surfaces;
    const auto it = surfaces.add(shape);
    const SurfaceRef from{it, floor, 0, {1, .5}};
    Growth growth;
    growth.setRules({.rateH = 1, .seed = 4});
    growth.setGoal(surfaces, {it, floor, 0, {3, .5}});
    growth.plant(surfaces, from, {1, 0, 0});
    run(growth, surfaces, 20);
    require(growth.state() == GrowthState::Reached && growth.attempts() == 0,
            "round the end of what does not reach right across");
    growth.setGoal(surfaces, {it, floor, 0, {5.5, .5}});
    require(growth.state() == GrowthState::NoRoute, "nothing leads past what does");
}

/// A goal it can not get to, though there is a way: three tries, and it stays where it is.
void noHeadway(Count& require) {
    Surfaces surfaces;
    const auto it = surfaces.add(room());
    const SurfaceRef from{it, 0, 0, {1, 1.5}}, to{it, 2, 0, {3, 1.5}};
    const GrowthRules never{.rateH = 1, .goalH = -1, .seed = 3}; // never near enough
    Growth growth;
    growth.setRules(never);
    growth.setGoal(surfaces, to);
    growth.plant(surfaces, from, {0, 0, -1});
    auto before = allocations();
    double longest = 0;
    int most = 0;
    for (int k = 0; k < 2000 && growth.state() == GrowthState::Growing; ++k) {
        growth.tick(surfaces);
        longest = std::max(longest, growth.withoutHeadwayM() - growth.patienceM());
        most = std::max(most, growth.attempts());
    }
    require(growth.state() == GrowthState::Dormant && growth.cause() == Cause::NoHeadway,
            "a goal it never gets to puts it to sleep");
    require(growth.attempts() == mostAttempts && most == mostAttempts, "after three attempts");
    require(longest < rate * .1 / .25 + .1 && growth.lengthM() < 13.5 + 4 * growth.patienceM(),
            "none of them longer than its patience");
    require(growth.cost().searches == 1 && allocations() == before,
            "on the search the goal was set with, and without taking memory");
    const double length = growth.lengthM();
    run(growth, surfaces, 100);
    require(growth.lengthM() == length && growth.state() == GrowthState::Dormant, "asleep it grows nothing");
    // Something else changes, and then something on its way.
    const auto other = surfaces.add(plate(1, 1), {{0, 40, 0}, 0});
    run(growth, surfaces, 5);
    require(growth.state() == GrowthState::Dormant && growth.lengthM() == length &&
                growth.attempts() == mostAttempts,
            "what changes elsewhere does not wake it");
    surfaces.remove(other);
    growth.setGoal(surfaces, from);
    require(growth.state() == GrowthState::Growing && growth.attempts() == 0 && growth.withoutHeadwayM() == 0,
            "another goal does");
    growth.plant(surfaces, from, {0, 0, -1});
    growth.setGoal(surfaces, to);
    for (int k = 0; k < 2000 && growth.state() == GrowthState::Growing; ++k) {
        growth.tick(surfaces);
    }
    require(growth.state() == GrowthState::Dormant, "again");
    growth.turn(surfaces, {1, 0, 0});
    require(growth.state() == GrowthState::Growing && growth.attempts() == 0, "a turn wakes it");
    growth.plant(surfaces, from, {0, 0, -1});
    run(growth, surfaces, 1);
    surfaces.setOpen(it, 0, false);
    surfaces.setOpen(it, 1, false);
    growth.tick(surfaces);
    require(growth.state() == GrowthState::NoRoute && growth.cause() == Cause::NoRoute,
            "where no way is left it is that, and no attempt is made");

    // Its own nature against the goal: up, where the goal is below.
    surfaces.setOpen(it, 0, true);
    surfaces.setOpen(it, 1, true);
    for (const std::uint64_t seed : {1, 2, 3}) {
        Growth climber;
        climber.setRules({.rateH = 1, .structure = .8, .climb = 1, .goal = .2, .seed = seed});
        climber.plant(surfaces, {it, 1, 0, {1, 1.5}}, {0, -1, 0});
        climber.setGoal(surfaces, from);
        run(climber, surfaces, 60);
        require(climber.state() == GrowthState::Reached && climber.lengthM() < 12,
                "a climber listens in the end and gets down to it");
    }

    // On an edge the last move may end on the other side of it.
    for (const std::uint64_t seed : {1, 2, 3, 4}) {
        Growth edge;
        edge.setRules({.rateH = 1, .seed = seed});
        edge.plant(surfaces, from, {0, 0, -1});
        edge.setGoal(surfaces, {it, 1, 0, {0, 1.2}});
        run(edge, surfaces, 30);
        require(edge.state() == GrowthState::Reached && edge.attempts() == 0, "a goal on an edge is reached");
    }

    // A screw goes round as well, and gets there.
    ShapeBuilder b;
    b.sweep(bar(0, 12, 49, .06, .06), {Role::Rib, u"bar"});
    const auto rod = surfaces.add(b.finish(), {{0, 30, 0}, 0});
    for (const double pitch : {.2, .5, 1.2}) {
        Growth screw;
        screw.setRules(
            {.rateH = 1, .ahead = .1, .structure = .1, .wrap = .9, .organic = 0, .spiralH = pitch});
        screw.plant(surfaces, {rod, 0, 0, {4, 3}}, {1, 0, 0});
        screw.setGoal(surfaces, {rod, 0, 0, {44, 3}});
        int tries = 0;
        for (int k = 0; k < 900 && screw.state() == GrowthState::Growing; ++k) {
            screw.tick(surfaces);
            tries = std::max(tries, screw.attempts());
        }
        double turned = 0;
        const auto points = screw.trail().points();
        for (std::size_t k = 1; k < points.size(); ++k) {
            const auto a = points[k - 1].at, c = points[k].at;
            turned += std::remainder(
                std::atan2(double(c.z), double(c.y)) - std::atan2(double(a.z), double(a.y)), 2 * pi);
        }
        require(screw.state() == GrowthState::Reached && tries == 0 && std::abs(turned) > 2 * 2 * pi,
                "winding round a bar to its goal is headway all the way");
    }
}

void moving(Count& require) {
    Surfaces surfaces;
    const auto shape = plate(2, 1);
    const auto one = surfaces.add(shape), two = surfaces.add(shape, {{2, 0, 0}, 0});
    Growth growth;
    growth.setRules({.rateH = 1, .structure = 0, .organic = 0});
    growth.plant(surfaces, {one, 0, 0, {1, .5}}, {1, 0, 0});
    run(growth, surfaces, 1);
    require(growth.tip().instance == two && growth.trail().pages().size() == 2 &&
                growth.trail().pages()[0].owner == one && growth.trail().pages()[1].owner == two,
            "the line lies on both plates");
    const std::vector<TrailPoint> before(growth.trail().points().begin(), growth.trail().points().end());
    const auto unmoved = [&] { // but for the last, up to where it was going straight on
        return std::ranges::equal(std::span(before).first(before.size() - 1),
                                  growth.trail().points().first(before.size() - 1),
                                  [](const TrailPoint& p, const TrailPoint& q) {
                                      return p.at.x == q.at.x && p.at.z == q.at.z && p.alongM == q.alongM;
                                  });
    };
    // Both go up together, by steps small enough to stay in touch.
    for (int k = 1; k <= 100; ++k) {
        surfaces.move(one, {{0, -.001 * k, 0}, 0});
        surfaces.move(two, {{2, -.001 * k, 0}, 0});
    }
    growth.tick(surfaces);
    require(growth.state() == GrowthState::Growing && unmoved(), "moved as a whole it grows on where it is");
    // Apart.
    surfaces.move(two, {{2.3, -.1, 0}, 0});
    const double length = growth.lengthM();
    run(growth, surfaces, 5);
    require(growth.state() == GrowthState::Suspended && growth.cause() == Cause::Parted &&
                growth.lengthM() == length && unmoved() && growth.trail().pages().size() == 2,
            "parted under its line it waits, and the line stays on either side");
    surfaces.move(two, {{2, -.1, 0}, 0});
    growth.tick(surfaces);
    require(growth.state() == GrowthState::Growing && near(growth.lengthM() - length, height * .1, 1e-6),
            "back together it grows on, by one tick and not by five seconds");
    // A line that only stands on one of them does not care.
    Growth other;
    other.plant(surfaces, {one, 0, 0, {.5, .5}}, {-1, 0, 0});
    other.tick(surfaces);
    surfaces.move(two, {{9, 0, 0}, 0});
    other.tick(surfaces);
    require(other.state() == GrowthState::Growing, "what never lay on the other plate grows on");
    // Planned over what parts: another search, no way.
    surfaces.move(two, {{2, -.1, 0}, 0});
    other.setGoal(surfaces, {two, 0, 0, {1, .5}});
    require(other.state() == GrowthState::Growing, "there is a way over the contact");
    surfaces.move(two, {{9, 0, 0}, 0});
    other.tick(surfaces);
    require(other.state() == GrowthState::NoRoute, "gone, there is none");
    surfaces.move(two, {{2, -.1, 0}, 0});
    run(other, surfaces, 60);
    require(other.state() == GrowthState::Reached && other.tip().instance == two, "back again it gets there");

    // Taken away, and another in its place.
    growth.tick(surfaces);
    surfaces.remove(two);
    growth.tick(surfaces);
    require(growth.state() == GrowthState::Suspended && growth.cause() == Cause::OwnerGone,
            "what it stands on is gone");
    const auto three = surfaces.add(shape, {{2, -.1, 0}, 0});
    run(growth, surfaces, 1);
    require(three.index == two.index && growth.state() == GrowthState::Suspended,
            "it does not take another thing in the same place for it");

    // Built anew: the same, then something else.
    Growth again;
    again.plant(surfaces, {one, 0, 0, {.5, .5}}, {1, 0, 0});
    run(again, surfaces, 1);
    const auto anew = surfaces.add(plate(2, 1), {{0, -.1, 0}, 0});
    require(again.rehome(surfaces, one, anew) && again.tip().instance == anew, "built anew and the same");
    surfaces.remove(one);
    const double at = again.lengthM();
    run(again, surfaces, 1);
    require(again.state() == GrowthState::Growing && near(again.lengthM() - at, rate, 1e-6),
            "it goes on there");
    const auto smaller = surfaces.add(plate(.6, .4), {{0, -.1, 0}, 0});
    require(!again.rehome(surfaces, anew, smaller) && again.state() == GrowthState::Suspended &&
                again.cause() == Cause::Regenerated,
            "built anew and not the same, it waits rather than jump");
}

void repeated(Count& require) {
    Surfaces surfaces;
    const auto it = surfaces.add(room());
    ShapeBuilder b;
    b.sweep(bar(0, 30, 100, .06, .05), {Role::Rib, u"bar"});
    const auto rod = surfaces.add(b.finish(), {{0, 30, 0}, 0});
    Growth growth;
    growth.setRules({.rateH = 1, .seed = 8});
    const SurfaceRef from{it, 0, 0, {1, 1.5}};
    growth.plant(surfaces, from, {1, 0, 0});
    run(growth, surfaces, 6);
    const std::vector<TrailPoint> first(growth.trail().points().begin(), growth.trail().points().end());
    const auto before = allocations();
    bool same = true;
    for (int k = 0; k < 100; ++k) {
        growth.plant(surfaces, from, {1, 0, 0});
        run(growth, surfaces, 6);
        same &= growth.trail().points().size() == first.size() &&
                growth.trail().points().back().at.x == first.back().at.x;
    }
    require(same, "planted a hundred times it grows the same line");
    require(allocations() == before, "and allocates nothing for it");
    growth.setRules({.rateH = 1, .wrap = .5});
    growth.plant(surfaces, {rod, 0, 0, {4, 3}}, {1, 0, 0});
    run(growth, surfaces, 10);
    require(allocations() == before && growth.lengthM() > 17, "nor does growing round a bar");
}
} // namespace

int main() {
    Count require;
    planting(require);
    clock(require);
    debt(require);
    ends(require);
    choosing(require);
    winding(require);
    goals(require);
    detours(require);
    parted(require);
    noHeadway(require);
    moving(require);
    repeated(require);
    std::printf("%d checks, %d failed\n", require.checks, require.failed);
    return require.failed ? 1 : 0;
}
