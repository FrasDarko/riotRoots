// MOVE: the ways everything else is made of, each along a line that is known beforehand or held against the
// cast.
#include "atlas/rhizome/plannedWay.hpp"
#include "atlas/rhizome/reference.hpp"
#include "atlas/rhizome/tests/common.hpp"
#include "prkos/geometry/polygonBooleans.hpp"
#include <cstdio>
#include <iterator>

namespace atlas::rhizome {
namespace {
/// A tip in the greenhouse, held against its cast and kept out of its window.
void againstCast(Probe& t, const rz::Growth& growth, const Scene& scene) {
    const auto cast = t.library().reference(Library::mainRoom);
    if (!cast) {
        t.unavailable("the cast of this level: only S1 has it");
        return;
    }
    t.onSurface(growth, scene, *cast, offCast);
    clearOfOpenings(t, growth, scene, *cast);
}

void flatWall(Probe& t) {
    rz::Growth growth;
    growth.setRules(t.plain());
    if (t.variant() == "greenhouse") {
        auto& scene = t.scene("S1");
        plant(t, growth, scene, t.anchor(scene, "P0"), {-1, 0, 0});
        t.grow(growth, scene, {.heights = .8});
        t.keep(growth, scene, "along the parapet");
        againstCast(t, growth, scene);
        return;
    }
    auto& scene = t.scene("S0");
    const auto& from = t.anchor(scene, "wall");
    plant(t, growth, scene, from, {1, 0, 0});
    constexpr int ticks = 240;
    t.grow(growth, scene, {.heights = 100, .ticks = ticks});
    t.keep(growth, scene, "straight on");
    const auto& rules = growth.rules();
    const double asked = ticks * rules.tickS * rules.rateH * H;
    const auto start = scene.inLevel(from.at).at, end = scene.inLevel(growth.tip()).at;
    t.near("length", growth.lengthM(), asked, tolerance("length.flat") * asked, "m");
    t.near("how far it came", math::length(end - start), growth.lengthM(), tolerance("length.flat") * asked,
           "m");
    t.near("it stays level", end.y, start.y, 1e-6, "m");
    t.near("speed", growth.lengthM() / (ticks * rules.tickS * H), rules.rateH,
           tolerance("speed") * rules.rateH, "H/s");
    // One in half a metre, so that every piece can be culled and lit on its own.
    t.atMost("points of a straight line", double(growth.trail().points().size()), growth.lengthM() / .45 + 2,
             "");
}

void overCorner(Probe& t) {
    const bool down = t.variant() == "wall to floor";
    auto& scene = t.scene("S0");
    const auto it = scene.find("room");
    const auto& where = scene.surfaces.placement(it);
    const auto& shape = scene.surfaces.shape(it);
    // On the wall at x 6, one metre from the corner.
    const double corner = down ? 0 : -5, way = down ? 1 : -1;
    const auto on = rz::projectAny(shape, {6, corner - way, 1.5}, .01);
    if (!t.is("the room has a wall", on.found)) {
        return;
    }
    const Anchor from{{it, on.patch, on.cursor, on.uv}, {0, way, 0}, {}};
    rz::Growth growth;
    growth.setRules(t.plain());
    plant(t, growth, scene, from, from.towards);
    t.grow(growth, scene, {.heights = 2 / H});
    t.keep(growth, scene, t.variant());
    const auto end = where.toLocal(scene.inLevel(growth.tip()).at);
    const double rest = growth.lengthM() - 1; // what is left of the way after the corner
    t.near("across the corner nothing is lost", end.x, 6 - rest, tolerance("seam"), "m");
    t.near("it lies on the next surface", end.y, corner, tolerance("seam"), "m");
    t.near("and goes straight on", end.z, 1.5, tolerance("seam"), "m");
    t.is("over one border", growth.passages().size() == 1);
    // A single step of a tenth of her height with the corner after three hundredths.
    auto close = from;
    close = moved(scene, close, close.towards, 1 - .03 * H);
    rz::Trace step;
    trace(scene.surfaces, close.at, from.towards, .1 * H, rz::WalkLimits{}, step);
    const auto there = where.toLocal(scene.inLevel(step.at).at);
    t.is("one step takes the corner", step.end == TraceEnd::Success && step.crossings == 1);
    t.near("and keeps the rest of its length", 6 - there.x, .07 * H, 1e-5, "m");
}

/// The way over "cove", or mirrored over "nose": a floor, a quarter of an arc, a metre of wall, a quarter, a
/// ceiling. From x 3; in the frame of the thing.
Vec3 overRoundings(double s, bool outer) {
    constexpr double r = .3, quarter = r * std::numbers::pi / 2;
    Vec3 at{3 + s, 0, 1.5};
    if (s > .7) {
        const double a = std::min(s - .7, quarter) / r;
        at = {3.7 + r * std::sin(a), -r + r * std::cos(a), 1.5};
        s -= .7 + quarter;
        if (s > 0) {
            at.y -= std::min(s, 1.);
            if (s > 1) {
                const double b = std::min(s - 1, quarter) / r;
                at = {3.7 + r * std::cos(b), -1 - r - r * std::sin(b), 1.5};
                at.x -= std::max(0., s - 1 - quarter);
            }
        }
    }
    if (outer) {
        at.y = -at.y;
    }
    return at;
}
void roundCorners(Probe& t) {
    rz::Growth growth;
    growth.setRules(t.plain());
    if (t.variant() == "greenhouse") { // up the right wall and over to the ceiling
        auto& scene = t.scene("S1");
        const auto& from = t.anchor(scene, "P6");
        plant(t, growth, scene, from, from.towards);
        t.grow(growth, scene, {.heights = 7 / H});
        t.keep(growth, scene, "over the rounded corner");
        t.is("it reaches the ceiling",
             scene.surfaces.shape(growth.tip().instance).patches[growth.tip().patch].role == Role::Ceiling);
        againstCast(t, growth, scene);
        return;
    }
    const bool outer = t.variant().starts_with("outer"), back = t.variant().ends_with("back");
    auto& scene = t.scene("S0");
    const auto it = scene.find(outer ? "nose" : "cove");
    const auto& where = scene.surfaces.placement(it);
    const double whole = .7 + 1 + .3 * std::numbers::pi + .7;
    const auto begin = overRoundings(back ? whole : 0, outer);
    const auto on = rz::projectAny(scene.surfaces.shape(it), begin, .01);
    if (!t.is("there is a surface to begin on", on.found)) {
        return;
    }
    const Anchor from{{it, on.patch, on.cursor, on.uv}, {1, 0, 0}, {}};
    plant(t, growth, scene, from, from.towards);
    t.grow(growth, scene, {.heights = (whole - .1) / H});
    t.keep(growth, scene, t.variant());
    const auto points = growth.trail().points();
    double worst = 0, sunk = 0;
    for (std::size_t k = 0; k < points.size(); ++k) {
        const auto known = [&](double s) { return overRoundings(back ? whole - s : s, outer); };
        const auto at = points[k].at.wide();
        t.look(where.toLevel(at), points[k].normal.wide());
        const double off = math::length(at - known(points[k].alongM));
        worst = std::max(worst, off);
        t.atMost("off the way known by formula", off, tolerance("length.curved") * whole, "m");
        if (k > 0) { // the middle of a straight piece: how far it cuts the corner or sinks into the edge
            const auto middle = (at + points[k - 1].at.wide()) * .5;
            const auto surface = projectAny(scene.surfaces.shape(it), middle, .02);
            sunk = std::max(sunk, surface.distanceM);
            t.is("every piece lies along a surface", surface.found);
            t.atMost("a straight piece off its curve", surface.distanceM, tolerance("formula"), "m");
        }
    }
    t.metric("furthest off the formula", worst * 1000, "mm");
    t.metric("deepest chord", sunk * 1000, "mm");
    t.near("borders on the way", double(growth.passages().size()), 4, 0, "");
    // All of it in one step.
    rz::Trace step;
    trace(scene.surfaces, from.at, from.towards, whole - .1, rz::WalkLimits{}, step);
    t.atLeast("borders in a single step", step.crossings, 3, "");
    t.is("one step goes all the way", step.end == TraceEnd::Success);
    t.atMost(
        "and ends at the same place",
        math::length(evaluate(scene.surfaces, step.at).at - overRoundings(back ? .1 : whole - .1, outer)),
        tolerance("length.curved") * whole, "m");
}

/// Along the rib at a place, away from the joint P8 looks away from.
void alongRib(Probe& t) {
    auto& scene = t.scene("S1");
    const auto& from = t.anchor(scene, t.variant() == "long rib" ? "P8" : "P1");
    auto rules = t.plain();
    rules.structure = 1;
    rules.axis = 1;
    rules.ahead = .4;
    rz::Growth growth;
    growth.setRules(rules);
    plant(t, growth, scene, from, from.towards);
    const auto rib = from.at.patch;
    // As far as the rib goes: a joint at its end is another test.
    double aligned = 0;
    int counted = 0;
    const auto& shape = scene.surfaces.shape(from.at.instance);
    t.grow(growth, scene, {.heights = 1.4}, [&](int) {
        const auto& tip = growth.tip();
        if (tip.patch == rib) {
            const auto here = evaluate(shape, rib, tip.cursor, tip.uv);
            aligned += std::abs(math::dot(growth.tangent(), math::normalized(here.du)));
            ++counted;
        }
    });
    t.keep(growth, scene, "along the rib");
    t.atLeast("length", growth.lengthM(), 1.4 * H - .05, "m");
    t.atLeast("how much it goes along the rib", counted ? aligned / counted : 0, .97, "");
    double low = 1e30, high = 0;
    for (const auto& point : growth.trail().points()) {
        const auto role = shape.patches[point.patch].role;
        t.is("it stays on the window", role == Role::Rib || role == Role::Joint);
        const auto& patch = shape.patches[point.patch];
        if (point.patch == rib) {
            const auto on = rz::project(shape, rib, point.at.wide(), point.normal.wide());
            const auto& sweep = shape.sweeps[patch.data];
            const auto width = math::length(evaluate(shape, rib, 0, {on.uv.x, 0}).at -
                                            evaluate(shape, rib, 0, {on.uv.x, sweep.lanes() * .5}).at);
            low = std::min(low, width);
            high = std::max(high, width);
        }
    }
    t.metric("the rib is from", low * 1000, "mm wide");
    t.metric("to", high * 1000, "mm wide");
    againstCast(t, growth, scene);
}

void roundRib(Probe& t) {
    auto& scene = t.scene("S1");
    const auto& from = t.anchor(scene, "P8");
    auto rules = t.plain();
    rules.wrap = 1;
    rules.ahead = .4;
    rules.spiralH = .45;
    rules.hand = t.variant() == "left" ? -1 : 1;
    rz::Growth growth;
    growth.setRules(rules);
    plant(t, growth, scene, from, from.towards);
    const auto rib = from.at.patch;
    const auto& shape = scene.surfaces.shape(from.at.instance);
    const auto& sweep = shape.sweeps[shape.patches[rib].data];
    // How often it goes round, by the angle about the middle of the rib and not by its coordinates.
    double turned = 0, unwound = 0, before = 0, first = 0, last = 0, way = 0;
    bool any = false;
    std::array<double, 4> quarter{}; // of its length: in front, on either side, behind
    const auto look = [&] {
        const auto& tip = growth.tip();
        if (tip.patch != rib) {
            return;
        }
        Vec3 centre{};
        for (int k = 0; k < 16; ++k) {
            centre =
                centre + evaluate(shape, rib, 0, {tip.uv.x, sweep.lanes() * (k + .5) / 16.}).at * (1. / 16);
        }
        const auto here = evaluate(shape, rib, 0, tip.uv);
        const auto axis = math::normalized(here.du) * (math::dot(here.du, from.towards) < 0 ? -1. : 1.);
        const auto side =
            math::normalized(math::cross(axis, {0, 0, -1})); // a right-handed screw turns this way
        const auto out = here.at - centre;
        const double angle = std::atan2(math::dot(out, side), -out.z);
        const double along = math::dot(centre, axis);
        if (any) {
            turned += std::remainder(angle - before, 2 * std::numbers::pi);
            quarter[std::size_t(std::lround(angle / (std::numbers::pi / 2)) + 4) % 4] +=
                growth.lengthM() - way;
        }
        if (std::abs(turned) < 2 * std::numbers::pi) { // it sets out along the rib: the first turn is longer
            first = along;
            unwound = std::abs(turned);
        }
        any = true;
        before = angle;
        last = along;
        way = growth.lengthM();
    };
    t.grow(growth, scene, {.heights = 2.5}, [&](int) { look(); });
    look();
    t.keep(growth, scene, t.variant() + " screw");
    const double turns = turned / (2 * std::numbers::pi);
    const double pitch =
        std::abs(last - first) / std::max(std::abs(turns) - unwound / (2 * std::numbers::pi), 1e-9);
    t.metric("turns", turns, "");
    t.metric("along the rib by one turn, after the first", pitch / H, "H");
    t.metric("of its way behind the rib", 100 * quarter[2] / std::max(way, 1e-9), "%");
    t.atLeast("full turns", std::abs(turns), 1.5, "");
    t.is("it turns the way it was told", (turns > 0) == (rules.hand > 0));
    t.near("the pitch it was given", pitch / H, rules.spiralH, .25 * rules.spiralH, "H");
    for (const double share : quarter) {
        t.atLeast("of its way on every side", share / std::max(way, 1e-9), .08, "");
    }
    againstCast(t, growth, scene);
}

void throughFork(Probe& t) {
    auto& scene = t.scene("S1");
    const auto fork = forkOf(scene);
    if (!t.is("the window has a middle joint with three ribs", fork.joint != none)) {
        return;
    }
    const auto& shape = scene.surfaces.shape(scene.anchor("P2")->at.instance);
    const auto arm = [&](std::string_view name) {
        return name == "lower" ? fork.lower : name == "left" ? fork.left : fork.right;
    };
    const auto dash = t.variant().find('-');
    const auto from = arm(std::string_view(t.variant()).substr(0, dash)),
               to = arm(std::string_view(t.variant()).substr(dash + 1));
    const auto it = scene.anchor("P2")->at.instance;
    const auto centre = (shape.patches[fork.joint].low.wide() + shape.patches[fork.joint].high.wide()) * .5;
    // On an arm, in front, some way from the joint.
    const auto on = [&](std::uint32_t rib, double away) {
        const auto& sweep = shape.sweeps[shape.patches[rib].data];
        const auto end = [&](double u) { return math::length(evaluate(shape, rib, 0, {u, 1}).at - centre); };
        const bool starts = end(.01) < end(sweep.steps() - .01);
        double u = starts ? .01 : sweep.steps() - .01, gone = 0;
        auto before = evaluate(shape, rib, 0, {u, 1}).at;
        while (gone < away && u > 0 && u < sweep.steps()) {
            u += starts ? .02 : -.02;
            const auto here = evaluate(shape, rib, 0, {u, 1}).at;
            gone += math::length(here - before);
            before = here;
        }
        rz::SurfaceRef best{it, rib, 0, {std::clamp(u, .02, sweep.steps() - .02), 0}};
        double front = 2;
        for (int k = 0; k < 32; ++k) {
            const double lane = sweep.lanes() * (k + .5) / 32;
            const double z = evaluate(shape, rib, 0, {best.uv.x, lane}).normal.z;
            if (z < front) {
                front = z;
                best.uv.y = lane;
            }
        }
        return best;
    };
    const auto start = on(from, .3), goal = on(to, .3);
    auto rules = t.plain();
    rules.goal = 1;
    rz::Growth growth;
    growth.setRules(rules);
    plant(t, growth, scene, {start, {}, {}}, centre - evaluate(scene.surfaces, start).at);
    growth.setGoal(scene.surfaces, goal);
    const auto state = t.grow(growth, scene, {.heights = 3});
    t.keep(growth, scene, t.variant());
    t.is("it arrives on the arm it was sent to", state == GrowthState::Reached && growth.tip().patch == to);
    t.atMost("from its goal", lengthBetween(shape, to, 0, growth.tip().uv, 0, goal.uv), tolerance("goal"),
             "m");
    int out = 0;
    for (const auto& passage : growth.passages()) {
        t.is("it goes nowhere but over these three", (passage.from == from || passage.from == fork.joint) &&
                                                         (passage.to == to || passage.to == fork.joint));
        out += passage.from == fork.joint;
    }
    t.near("ways it takes out of the joint", out, 1, 0, "");
    againstCast(t, growth, scene);
}

void clearOfGlass(Probe& t) {
    auto& scene = t.scene("S1");
    const auto& from = t.anchor(scene, "P0");
    rz::Growth growth;
    if (t.variant() == "to the other side") {
        const auto& to = t.anchor(scene, "P7");
        auto rules = t.preset("P01");
        rules.goal = 1;
        growth.setRules(rules);
        plant(t, growth, scene, from, from.towards);
        growth.setGoal(scene.surfaces, to.at);
        const auto state = t.grow(growth, scene, {.heights = 30, .ticks = 3000});
        t.is("it gets there", state == GrowthState::Reached);
        const double straight = math::length(scene.inLevel(to.at).at - scene.inLevel(from.at).at);
        t.metric("way", growth.lengthM(), "m");
        t.metric("straight through the glass it would be", straight, "m");
        t.atLeast("longer than through the opening", growth.lengthM(), straight, "m");
    } else {
        growth.setRules(t.preset(t.variant()));
        plant(t, growth, scene, from, from.towards);
        t.grow(growth, scene, {.heights = 12, .ticks = 600});
        t.metric("grown", growth.lengthM() / H, "H");
        t.event("ends " + std::string(nameOf(growth.state())));
        t.atLeast("it gets somewhere", growth.lengthM() / H, 3, "H");
    }
    t.keep(growth, scene, t.variant());
    againstCast(t, growth, scene);
}

/// The place at the end of a rib that lies the way it is going, .3 H before what comes there.
rz::SurfaceRef endOf(const Scene& scene, const Anchor& from) {
    const auto& shape = scene.surfaces.shape(from.at.instance);
    const auto& sweep = shape.sweeps[shape.patches[from.at.patch].data];
    const auto here = evaluate(shape, from.at.patch, from.at.cursor, from.at.uv);
    auto best = from.at;
    double furthest = 0;
    for (int k = 1; k < 100; ++k) {
        auto at = from.at;
        at.uv.x = sweep.steps() * k / 100.;
        const auto way = evaluate(shape, at.patch, at.cursor, at.uv).at - here.at;
        if (math::dot(way, from.towards) > 0 && math::length(way) > furthest) {
            furthest = math::length(way);
            best = at;
        }
    }
    return best;
}
/// Whoever can not get nearer to its goal stops, and whoever goes round on purpose does not.
void roundInCircles(Probe& t) {
    const auto kind = t.variant();
    auto& scene = t.scene("S1");
    const auto& from = t.anchor(scene, kind == "a screw gets there" ? "P8" : "P0");
    auto rules = t.preset(kind == "against its nature"   ? "P02"
                          : kind == "a screw gets there" ? "P03"
                                                         : "P01");
    auto goal = t.anchor(scene, "P7").at;
    if (kind == "out of reach") {
        rules.goalH = -1; // no place is near enough
    } else if (kind == "no way") {
        const auto other = std::ranges::find_if(
            scene.things, [&](const Scene::Thing& thing) { return !(thing.instance == from.at.instance); });
        if (other == scene.things.end()) {
            throw CannotRun("the level has one building only");
        }
        goal = {other->instance, 0, 0, {}};
    } else if (kind == "a screw gets there") {
        goal = endOf(scene, from);
    } else { // down on the floor, where a climber does not want to go
        const auto& shape = scene.surfaces.shape(from.at.instance);
        const auto here = evaluate(shape, from.at.patch, from.at.cursor, from.at.uv);
        double nearest = 1e30;
        for (std::uint32_t p = 0; p < shape.patches.size(); ++p) {
            if (shape.patches[p].role == Role::Floor) {
                const auto found = project(shape, p, here.at + Vec3{0, 1, -1});
                if (found.found && found.distanceM < nearest) {
                    nearest = found.distanceM;
                    goal = {from.at.instance, found.patch, found.cursor, found.uv};
                }
            }
        }
    }
    rz::Growth growth;
    growth.setRules(rules);
    plant(t, growth, scene, from, from.towards);
    growth.setGoal(scene.surfaces, goal);
    const double away = std::max(0., growth.route().from(scene.surfaces, from.at).distanceM);
    int most = 0;
    double longest = 0;
    const auto state = t.grow(growth, scene, {.heights = 60, .ticks = 3000}, [&](int) {
        most = std::max(most, growth.attempts());
        longest = std::max(longest, growth.withoutHeadwayM());
    });
    t.keep(growth, scene, kind);
    t.event("ends " + std::string(nameOf(state)) + ", " + std::string(nameOf(growth.cause())));
    t.metric("grown", growth.lengthM() / H, "H");
    t.metric("the way there", away / H, "H");
    t.metric("longest without headway", longest / H, "H");
    t.metric("attempts", std::max(most, growth.attempts()), "");
    t.near("searches", double(growth.cost().searches), 1, 0, "");
    if (kind == "no way") {
        t.is("it says that there is no way", state == GrowthState::NoRoute);
        t.near("grown for it", growth.lengthM(), 0, 1e-9, "m");
        return;
    }
    if (kind != "out of reach") {
        t.is("it gets there", state == GrowthState::Reached);
        t.is("a screw is no going round in circles", kind != "a screw gets there" || most == 0);
        return;
    }
    t.is("it falls asleep", state == GrowthState::Dormant && growth.cause() == rz::Cause::NoHeadway);
    t.near("after so many attempts", growth.attempts(), rz::mostAttempts, 0, "");
    t.atMost("grown in vain", growth.lengthM() - away, 5 * H, "m");
    const double length = growth.lengthM();
    for (int k = 0; k < 500; ++k) {
        growth.tick(scene.surfaces);
    }
    t.near("grown asleep", growth.lengthM() - length, 0, 1e-9, "m");
}
/// To goals in other rooms: by the crossings the building really has, another way where one is shut, and not
/// a step where nothing leads there.
void intoAnotherRoom(Probe& t) {
    const auto kind = t.variant();
    auto& scene = t.scene("S1");
    const auto on = [&](Vec3 at) {
        const auto found = scene.near(at, .1);
        if (!found) {
            throw CannotRun("the level has changed: nothing at the place it starts from or wants to get to");
        }
        return *found;
    };
    const auto from = on({6, -.6, 3.8}); // the first of three rooms in a row, on the rear wall
    auto goal = on({36, -5.2, 3.8});     // the last of them, a floor higher
    if (kind == "another building") {
        goal = on({51, -1.6, 3.8});
    } else if (kind == "cut off") { // on the strip of the front that a window parts from the rest
        goal = on({35.37, -8.74, 0});
    }
    Experiment experiment(std::shared_ptr<Scene>(&scene, [](Scene*) {}));
    auto rules = t.plain();
    rules.goal = 1;
    experiment.setRules(rules);
    experiment.aim(goal);
    experiment.plant(from, {1, 0, 0});
    auto& growth = experiment.growth();
    const auto way = plannedWay(experiment);
    t.event("from " + way.startRoom + " to " + way.goalRoom);
    if (kind == "another building" || kind == "cut off") {
        t.is("it says at once that there is no way", growth.state() == GrowthState::NoRoute);
        t.grow(growth, scene, {.heights = 60, .ticks = 200});
        t.near("grown for it", growth.lengthM(), 0, 1e-9, "m");
        t.near("searches", double(growth.cost().searches), 1, 0, "");
        t.is("and why: " + whyNot(experiment), !whyNot(experiment).empty());
        return;
    }
    t.is("it knows both rooms", way.startRoom == "propagation" && way.goalRoom == "loft");
    t.is("and the way through the one between them",
         way.crossings.size() == 2 && way.crossings[0].from == "propagation" &&
             way.crossings[0].to == "great-house" && way.crossings[1].to == "loft");
    const double first = std::max(0., growth.route().from(scene.surfaces, from).distanceM);
    const double straight = math::length(way.stops.back().at - way.stops.front().at);
    double furthest = 0;
    std::uint32_t shut = none;
    const auto state = t.grow(growth, scene, {.heights = 80, .ticks = 4000}, [&](int) {
        const auto here = evaluate(scene.surfaces, growth.tip()).at;
        furthest = std::max(furthest, math::length(here - way.stops.back().at) - straight);
        if (kind == "a crossing is shut" && shut == none && growth.lengthM() > 6 * H) {
            // The next portal of its way, before it gets there.
            const auto now = plannedWay(experiment);
            const auto& shape = scene.surfaces.shape(from.instance);
            for (std::size_t k = 2; k + 1 < now.stops.size() && shut == none; ++k) {
                if (now.stops[k].gate != none) {
                    shut = shape.gates[now.stops[k].gate].portal;
                }
            }
            if (shut != none) {
                scene.surfaces.setOpen(from.instance, shut, false);
            }
        }
    });
    if (shut != none) {
        scene.surfaces.setOpen(from.instance, shut, true);
    }
    t.keep(growth, scene, kind);
    t.metric("the way there", first / H, "H");
    t.metric("grown", growth.lengthM() / H, "H");
    t.metric("further from its goal than at first, at most", furthest / H, "H");
    t.metric("attempts", growth.attempts(), "");
    t.is("it gets there", state == GrowthState::Reached);
    if (kind == "a crossing is shut") {
        t.is("one was shut on its way", shut != none);
        t.is("and the line does not lead through it",
             std::ranges::none_of(growth.passages(), [&](const auto& p) {
                 return p.portal == int(shut) && p.alongM > 6 * H + .1;
             }));
        t.near("searches", double(growth.cost().searches), 2, 0, "");
    } else {
        t.near("searches", double(growth.cost().searches), 1, 0, "");
        t.atMost("grown beyond the way it planned", growth.lengthM() - first, .15 * first, "m");
    }
}

/// From the rear wall on to a slab that runs back to it, over the slab and from its underside on to the wall
/// again: only over what lies bare, and never through the slab.
void overPlatform(Probe& t) {
    auto& scene = t.scene("S1");
    struct Places {
        const Scene::Thing* thing{};
        rz::SurfaceRef above, top, under, below;
        Vec3 inside{}; ///< In the middle of the slab's foot.
    };
    std::optional<Places> found;
    for (const auto& thing : scene.things) {
        const auto& shape = scene.surfaces.shape(thing.instance);
        const auto on = [&](Vec3 at, Role role, bool ofPlatform) -> std::optional<rz::SurfaceRef> {
            for (std::uint32_t p = 0; p < shape.patches.size(); ++p) {
                const auto& patch = shape.patches[p];
                if (patch.role != role || thing.ofPlatform(shape.regions[patch.region]) != ofPlatform) {
                    continue;
                }
                if (const auto here = project(shape, p, at); here.found && here.distanceM < .02) {
                    return rz::SurfaceRef{thing.instance, p, here.cursor, here.uv};
                }
            }
            return {};
        };
        for (const auto& patch : shape.patches) {
            if (found || patch.role != Role::Floor || !thing.ofPlatform(shape.regions[patch.region]) ||
                patch.high.x - patch.low.x < 2 * H) {
                continue;
            }
            const double deep = patch.high.z;
            const auto p = std::uint32_t(&patch - shape.patches.data());
            for (double share = .5; !found && share > .1; share -= .05) {
                for (const double x : {std::lerp(patch.low.x, patch.high.x, share),
                                       std::lerp(patch.low.x, patch.high.x, 1 - share)}) {
                    const auto upper = project(shape, p, {x, patch.high.y, deep / 2});
                    const double top = upper.found ? evaluate(shape, p, upper.cursor, upper.uv).at.y : 0;
                    for (double thick = .1; upper.found && !found && thick < 1; thick += .01) {
                        const auto under = on({x, top + thick, deep / 2}, Role::Ceiling, true),
                                   above = on({x, top - .4 * H, deep}, Role::Rear, false),
                                   below = on({x, top + thick + .4 * H, deep}, Role::Rear, false);
                        if (under && above && below) {
                            found = {&thing, *above, {thing.instance, p, upper.cursor, upper.uv},
                                     *under, *below, {x, top + thick / 2, deep}};
                        }
                    }
                }
            }
        }
    }
    if (!found) {
        throw CannotRun("the level has no platform with bare wall over and under it");
    }
    const auto& shape = scene.surfaces.shape(found->thing->instance);
    double closed = 0;
    for (const auto& border : shape.borders) {
        if (found->thing->ofPlatform(shape.regions[shape.patches[border.patch].region])) {
            closed += border.twin == none
                          ? math::length(cornerOf(shape, border, true) - cornerOf(shape, border, false))
                          : 0;
        }
    }
    // Where the cove of a wall begins beside it, a few millimetres of its foot have no partner.
    t.atMost("edges of the platform that lead nowhere", closed, .02, "m");
    for (int k = -4; k <= 4; ++k) { // where the slab stands, the wall behind it is no surface
        const auto at = found->inside + Vec3{k * .1 * H, 0, 0};
        t.look(at);
        t.is("nothing to grow on inside the slab", !rz::projectAny(shape, at, .1).found);
    }
    auto rules = t.plain();
    rules.goal = 1;
    rz::Growth growth;
    growth.setRules(rules);
    plant(t, growth, scene, {found->above, {}, {}}, {0, 1, 0});
    std::vector<rz::Passage> over;
    for (const auto& [goal, what] : {std::pair{found->top, "it gets on to the platform"},
                                     std::pair{found->under, "over its edge to its underside"},
                                     std::pair{found->below, "and back on to the wall under it"}}) {
        growth.setGoal(scene.surfaces, goal);
        const double before = growth.lengthM();
        const auto state = t.grow(growth, scene, {.heights = growth.lengthM() / H + 12, .ticks = 2000});
        if (!t.is(what, state == GrowthState::Reached && growth.tip().patch == goal.patch)) {
            break;
        }
        std::ranges::copy_if(growth.passages(), std::back_inserter(over),
                             [&](const auto& passage) { return passage.alongM >= before; });
    }
    t.keep(growth, scene, "over the platform");
    t.metric("grown", growth.lengthM() / H, "H");
    const auto passes = [&](std::uint32_t from, std::uint32_t to) {
        return std::ranges::any_of(over, [&](const auto& p) { return p.from == from && p.to == to; });
    };
    t.is("from the wall it passes straight on to the top", passes(found->above.patch, found->top.patch));
    t.is("and from the underside straight on to the wall", passes(found->under.patch, found->below.patch));
    if (const auto* cast = t.library().cast(found->thing->name)) {
        std::vector<prkos::geometry::LabelledRing> solid;
        for (const auto& ring : cast->section) {
            solid.push_back(prkos::geometry::labelled(ring.ring, 0));
        }
        const auto points = growth.trail().points();
        for (std::size_t k = 0; k + 1 < points.size(); ++k) {
            // Behind the rounded front edge the solid is what the section covers.
            const auto at =
                (points[k].at.wide() + points[k + 1].at.wide()) * .5 + points[k].normal.wide() * .01;
            if (at.z > .3) {
                t.look(at);
                t.is("it never passes through the solid", !prkos::geometry::covers(solid, {at.x, at.y}));
            }
        }
    }
    if (const auto cast = t.library().reference(found->thing->name)) {
        t.onSurface(growth, scene, *cast, offCast);
    }
}
} // namespace

void addPaths(std::vector<TestSpec>& all) {
    all.push_back({.id = "MOVE-01",
                   .group = "MOVE",
                   .title = "Along a flat wall",
                   .expects = "The length asked for, dead straight, with no point too many",
                   .scene = "S0",
                   .covers = "T01",
                   .main = true,
                   .variants = {"known", "greenhouse"},
                   .run = flatWall});
    all.push_back({.id = "MOVE-03",
                   .group = "MOVE",
                   .title = "From one surface to the next",
                   .expects = "Nothing of its length is lost at the corner",
                   .scene = "S0",
                   .covers = "T02",
                   .main = true,
                   .variants = {"wall to floor", "wall to ceiling"},
                   .run = overCorner});
    all.push_back({.id = "MOVE-05",
                   .group = "MOVE",
                   .title = "Round corners, from inside and outside",
                   .expects = "On the arc all the way, neither cutting it nor sinking in",
                   .scene = "S0",
                   .covers = "T03",
                   .main = true,
                   .variants = {"inner", "inner back", "outer", "outer back", "greenhouse"},
                   .run = roundCorners});
    all.push_back({.id = "MOVE-07",
                   .group = "MOVE",
                   .title = "Along a rib of the window",
                   .expects = "It follows the rib where that bends and changes its width",
                   .scene = "S1",
                   .covers = "T04",
                   .main = true,
                   .variants = {"long rib", "lower rib"},
                   .run = alongRib});
    all.push_back({.id = "MOVE-08",
                   .group = "MOVE",
                   .title = "Round a rib as a screw",
                   .expects = "Full turns of the pitch and the hand it was given, behind the rib too",
                   .scene = "S1",
                   .covers = "T05",
                   .main = true,
                   .variants = {"right", "left"},
                   .run = roundRib});
    all.push_back(
        {.id = "MOVE-09",
         .group = "MOVE",
         .title = "Through a joint of three ribs",
         .expects = "In on one arm and out on the one it was sent to, once",
         .scene = "S1",
         .covers = "T06",
         .main = true,
         .variants = {"lower-left", "lower-right", "left-lower", "right-lower", "left-right", "right-left"},
         .run = throughFork});
    all.push_back({.id = "MOVE-10",
                   .group = "MOVE",
                   .title = "Round the window, never through it",
                   .expects = "No piece of the line in an opening, whatever the preset",
                   .scene = "S1",
                   .covers = "T07",
                   .main = true,
                   .variants = {"to the other side", "P01", "P02", "P03", "P04", "P05"},
                   .run = clearOfGlass});
    all.push_back({.id = "NAV-03",
                   .group = "NAV",
                   .title = "On to its goal or asleep, never round",
                   .expects = "At its goal, or stopped after three attempts; a screw is no circle",
                   .scene = "S1",
                   .variants = {"against its nature", "out of reach", "no way", "a screw gets there"},
                   .run = roundInCircles});
    all.push_back({.id = "NAV-04",
                   .group = "NAV",
                   .title = "From a wall over a platform",
                   .expects = "Wall, top, edge, underside and wall again; nothing inside the slab",
                   .scene = "S1",
                   .run = overPlatform});
    all.push_back(
        {.id = "NAV-05",
         .group = "NAV",
         .title = "Into another room",
         .expects = "There by the crossings, by another way when one is shut; no step where none leads",
         .scene = "S1",
         .variants = {"two rooms on", "a crossing is shut", "another building", "cut off"},
         .run = intoAnotherRoom});
}
} // namespace atlas::rhizome
