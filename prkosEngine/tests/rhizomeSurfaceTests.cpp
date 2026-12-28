// Moves over small surfaces whose answers are known: lengths, borders, round bodies and what is broken.
#include "prkos/rhizome/walk.hpp"
#include "testing/require.hpp"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <new>
#include <numbers>
#include <random>

namespace {
std::size_t allocations = 0;
}
void* operator new(std::size_t size) {
    ++allocations;
    if (void* p = std::malloc(size)) {
        return p;
    }
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept {
    std::free(p);
}
void operator delete(void* p, std::size_t) noexcept {
    std::free(p);
}

using namespace prkos::rhizome;
using prkos::testing::Count;

namespace {
constexpr double pi = std::numbers::pi;
constexpr double height = 1.75;
const WalkLimits limits = WalkLimits::forHeight(height);
Trace path;

bool near(double a, double b, double tolerance) {
    return std::abs(a - b) <= tolerance;
}
bool near(Vec3 a, Vec3 b, double tolerance) {
    return length(a - b) <= tolerance;
}
bool near(Vec2 a, Vec2 b, double tolerance) {
    return length(a - b) <= tolerance;
}
double drawn(const Trace& t) {
    double sum = 0;
    for (std::size_t k = 1; k < t.count; ++k) {
        sum += length(t.points[k].at - t.points[k - 1].at);
    }
    return sum;
}
/// A move of any length, in as many tries as its limits ask for.
TraceEnd travel(const Surfaces& surfaces, SurfaceRef& at, Vec3& tangent, double lengthM, double& gone) {
    gone = 0;
    for (int k = 0; k < 400; ++k) {
        trace(surfaces, at, tangent, lengthM - gone, limits, path);
        at = path.at;
        tangent = path.tangent;
        gone += path.lengthM;
        if (path.end != TraceEnd::Deferred) {
            return path.end;
        }
    }
    return TraceEnd::Deferred;
}

/// A round bar along x, its knots on a circle; its section may change along it.
SweepPlan bar(double from, double to, int stations, double r0, double r1, int knots = 16, bool ends = true) {
    SweepPlan plan;
    plan.tube = plan.smooth = true;
    for (int k = 0; k < stations; ++k) {
        const double f = double(k) / (stations - 1);
        const auto r = float(r0 + (r1 - r0) * f);
        plan.stations.push_back(
            {Point3::of({from + (to - from) * f, 0, 0}), {0, 1, 0}, {0, 0, 1}, {r, r, r}, 0});
    }
    const double step = 2 * pi / knots;
    for (int k = 0; k < knots; ++k) {
        const double a = -k * step; // this way round the normal points out
        // The slope a cubic needs to follow a circle through its knots.
        const double slope = 4 * std::tan(step / 4);
        plan.knots.push_back({{float(std::cos(a)), 0, 0},
                              {float(std::sin(a)), 0, 0},
                              {float(std::sin(a) * slope), 0, 0},
                              {float(-std::cos(a) * slope), 0, 0}});
    }
    if (!ends) {
        plan.first = plan.last = Closed::Unmodelled;
    }
    return plan;
}
/// A floor 4 x 3, a wall at its right end 5 high, a ceiling back over it.
std::shared_ptr<const Shape> room() {
    ShapeBuilder b;
    b.plane({{0, 0, 0}, {1, 0, 0}, {0, 0, 1}}, {{{0, 0}, {4, 0}, {4, 3}, {0, 3}}}, {Role::Floor, u"room"});
    b.plane({{4, 0, 0}, {0, -1, 0}, {0, 0, 1}}, {{{0, 0}, {5, 0}, {5, 3}, {0, 3}}}, {Role::Wall, u"room"});
    b.plane({{4, -5, 0}, {-1, 0, 0}, {0, 0, 1}}, {{{0, 0}, {4, 0}, {4, 3}, {0, 3}}},
            {Role::Ceiling, u"room"});
    b.joinCoincident();
    return b.finish();
}

void planes(Count& require) {
    ShapeBuilder b;
    // A hole between two places that are both on the plate: a narrow slit of glass.
    const auto plate = b.plane({{0, 0, 0}, {1, 0, 0}, {0, 1, 0}},
                               {{{0, 0}, {10, 0}, {10, 6}, {0, 6}}, {{5, 1}, {5, 5}, {5.01, 5}, {5.01, 1}}},
                               {Role::Panel, u"plate"});
    for (std::uint32_t k = 4; k < 8; ++k) {
        b.close(plate, k, Closed::Glass);
    }
    const auto shape = b.finish();
    require(shape->report.problems.empty(), "a plate with a slit has nothing wrong with it");
    Surfaces surfaces;
    const auto it = surfaces.add(shape);
    const auto here = evaluate(surfaces, {it, plate, 0, {2, 2}});
    require(here.valid && near(here.at, {2, 2, 0}, 1e-9) && near(here.normal, {0, 0, 1}, 1e-9),
            "a place on a plate");
    trace(surfaces, {it, plate, 0, {1, .5}}, {1, .1, .7}, height, limits, path);
    require(path.end == TraceEnd::Success && near(path.lengthM, height, 1e-7) &&
                near(drawn(path), height, 1e-6),
            "a move by H over a plate covers H");
    trace(surfaces, {it, plate, 0, {4, 3}}, {1, 0, 0}, 2, limits, path);
    require(path.end == TraceEnd::Boundary && path.closed == Closed::Glass && near(path.at.uv.x, 5, 1e-6),
            "a move across a narrow slit stops at its first edge");
    require(contains(*shape, plate, {5.5, 3}) && !contains(*shape, plate, {5.005, 3}),
            "the slit is not on the plate");
    require(!clearWay(*shape, plate, {4, 3}, {6, 3}) && clearWay(*shape, plate, {4, .5}, {6, .5}),
            "what is in sight");
    const auto spot = project(*shape, plate, {5.004, 3, .4});
    require(spot.found && near(spot.uv.x, 5, 1e-6),
            "the nearest place of a plate to its slit is on the edge");
    // Along an edge, begun on it.
    trace(surfaces, {it, plate, 0, {1, 0}}, {1, 0, 0}, 3, limits, path);
    require(path.end == TraceEnd::Success && near(path.at.uv, Vec2{4, 0}, 1e-6),
            "a move along the very edge");
}

void corners(Count& require) {
    const auto shape = room();
    require(shape->report.problems.empty() && shape->portals.size() == 2 && shape->report.pairs == 2,
            "a floor, a wall and a ceiling have two portals");
    Surfaces surfaces;
    const auto it = surfaces.add(shape);
    // .03 H before the wall with .10 H to go: .07 H are left on the other side.
    trace(surfaces, {it, 0, 0, {4 - .03 * height, 1}}, {1, 0, 0}, .1 * height, limits, path);
    require(path.end == TraceEnd::Success && path.at.patch == 1 && path.crossings == 1 &&
                near(path.at.uv, Vec2{.07 * height, 1}, 1e-6) && near(path.tangent, {0, -1, 0}, 1e-9),
            "what is left of a move goes on up the wall");
    require(near(path.lengthM, .1 * height, 1e-6), "and its length counts once");
    // Askew: what goes along the edge stays, what goes across it turns.
    const Vec3 askew{std::sqrt(.75), 0, .5};
    trace(surfaces, {it, 0, 0, {3, 1}}, askew, 1.6, limits, path);
    require(path.at.patch == 1 && near(path.tangent, {0, -std::sqrt(.75), .5}, 1e-9),
            "a direction round a corner");
    // From the floor to the ceiling and back, in one line each.
    SurfaceRef at{it, 0, 0, {2, 1.5}};
    Vec3 tangent{1, 0, 0};
    double gone;
    require(travel(surfaces, at, tangent, 8, gone) == TraceEnd::Success && at.patch == 2 &&
                near(gone, 8, 1e-6),
            "floor, wall, ceiling");
    require(travel(surfaces, at, tangent = -tangent, 8, gone) == TraceEnd::Success && at.patch == 0 &&
                near(at.uv, Vec2{2, 1.5}, 1e-5),
            "and back to where it began");
    // Begun on the edge itself, either way.
    trace(surfaces, {it, 0, 0, {4, 1}}, {1, 0, 0}, .5, limits, path);
    require(path.end == TraceEnd::Success && path.at.patch == 1 && near(path.lengthM, .5, 1e-9),
            "begun on an edge");
    trace(surfaces, {it, 1, 0, {0, 1}}, {0, 1, 0}, .5, limits, path);
    require(path.end == TraceEnd::Success && path.at.patch == 0 && near(path.at.uv, Vec2{3.5, 1}, 1e-6),
            "begun on it from the other side");
    // Out through the front end.
    trace(surfaces, {it, 0, 0, {1, 1}}, {0, 0, -1}, 5, limits, path);
    require(path.end == TraceEnd::Boundary && path.closed == Closed::End && near(path.lengthM, 1, 1e-6),
            "the end");
    // A shut portal, and open again.
    const auto before = surfaces.topology();
    surfaces.setOpen(it, shape->borders[path.border].portal, false); // it has none: nothing happens
    require(surfaces.topology() == before, "an edge without a portal cannot be shut");
    surfaces.setOpen(it, 0, false);
    trace(surfaces, {it, 0, 0, {3, 1}}, {1, 0, 0}, 3, limits, path);
    require(path.end == TraceEnd::Boundary && path.closed == Closed::Shut && surfaces.topology() > before,
            "shut");
    surfaces.setOpen(it, 0, true);
    trace(surfaces, {it, 0, 0, {3, 1}}, {1, 0, 0}, 3, limits, path);
    require(path.end == TraceEnd::Success && path.at.patch == 1, "open again");
}

/// Three walls of a cube that share a corner, and the same as a mesh.
void vertices(Count& require) {
    ShapeBuilder b;
    b.plane({{0, 0, 0}, {1, 0, 0}, {0, 1, 0}}, {{{0, 0}, {1, 0}, {1, 1}, {0, 1}}}, {}); // z = 0, faces z
    b.plane({{0, 0, 0}, {0, 1, 0}, {0, 0, 1}}, {{{0, 0}, {1, 0}, {1, 1}, {0, 1}}}, {}); // x = 0, faces x
    b.plane({{0, 0, 0}, {0, 0, 1}, {1, 0, 0}}, {{{0, 0}, {1, 0}, {1, 1}, {0, 1}}}, {.number = 1}); // y = 0
    b.joinCoincident();
    const auto shape = b.finish();
    require(shape->portals.size() == 3 && shape->report.problems.empty(), "three faces of an inner corner");
    Surfaces surfaces;
    const auto it = surfaces.add(shape);
    trace(surfaces, {it, 0, 0, {.5, .5}}, {-1, -1, 0}, 1.2, limits, path);
    require(path.end == TraceEnd::Success && near(path.lengthM, 1.2, 1e-6) && path.at.patch != 0,
            "a move straight into the corner of three faces comes out on one of them");
    trace(surfaces, {it, 0, 0, {0, 0}}, {-1, -.5, 0}, .3, limits, path);
    require(path.end == TraceEnd::Success && near(path.lengthM, .3, 1e-6), "and one begun in the corner");

    MeshPlan cube;
    for (int k = 0; k < 8; ++k) {
        cube.points.push_back({double(k & 1), double(k >> 1 & 1), double(k >> 2 & 1)});
    }
    const auto side = [&](std::uint32_t p, std::uint32_t q, std::uint32_t r, std::uint32_t s) {
        cube.triangles.push_back({p, q, r});
        cube.triangles.push_back({p, r, s});
    };
    side(0, 2, 3, 1); // z = 0, faces -z
    side(4, 5, 7, 6);
    side(0, 1, 5, 4); // y = 0, faces -y
    side(2, 6, 7, 3);
    side(0, 4, 6, 2); // x = 0, faces -x
    side(1, 3, 7, 5);
    ShapeBuilder m;
    const auto patch = m.mesh(cube, {});
    const auto body = m.finish();
    require(body->report.problems.empty() && body->patches[patch].borders == 0, "a closed cube has no rim");
    const auto box = surfaces.add(body);
    const auto start = project(*body, patch, {.5, .3, -1});
    require(start.found && near(start.distanceM, 1, 1e-9), "the nearest place of a cube");
    SurfaceRef at{box, patch, start.cursor, start.uv};
    Vec3 tangent{1, 0, 0};
    double gone;
    require(travel(surfaces, at, tangent, 4, gone) == TraceEnd::Success && near(gone, 4, 1e-6) &&
                near(evaluate(surfaces, at).at, {.5, .3, 0}, 1e-6) && near(tangent, {1, 0, 0}, 1e-6),
            "once round a cube ends where it began");
    std::mt19937 random(7);
    std::uniform_real_distribution<double> any(-1, 1);
    for (int k = 0; k < 200; ++k) {
        SurfaceRef from{box, patch, start.cursor, start.uv};
        Vec3 way{any(random), any(random), 0};
        const auto end = travel(surfaces, from, way, 7, gone);
        const auto p = evaluate(surfaces, from).at;
        const double out = std::max({std::abs(p.x - .5), std::abs(p.y - .5), std::abs(p.z - .5)});
        require(end == TraceEnd::Success && near(gone, 7, 1e-5) && near(out, .5, 1e-6),
                "any way over a cube");
    }
}

void bars(Count& require) {
    ShapeBuilder b;
    const auto straight = b.sweep(bar(0, 6, 25, .06, .06), {Role::Rib, u"bar"});
    const auto shape = b.finish();
    require(shape->report.problems.empty(), "a bar has nothing wrong with it");
    Surfaces surfaces;
    const auto it = surfaces.add(shape);
    double worst = 0;
    for (double u = 0; u <= 24; u += .13) {
        for (double v = 0; v < 16; v += .11) {
            const auto e = evaluate(*shape, straight, 0, {u, v});
            worst = std::max(worst, std::abs(std::hypot(e.at.y, e.at.z) - .06));
        }
    }
    require(worst < 2e-5, "a smooth section of 16 knots is a circle to .02 mm");
    const auto e = evaluate(*shape, straight, 0, {3, 0});
    require(near(dot(e.normal, {0, 1, 0}), 1, 1e-4), "the normal of a bar points out");

    for (const double pitch : {0., .2, .5, 1.3}) {
        for (const double way : {1., -1.}) {
            const double round = 2 * pi * .06, angle = std::atan2(round, pitch);
            const double turn = std::hypot(pitch, round);
            const Vec3 out = evaluate(*shape, straight, 0, {4, 3}).normal;
            const Vec3 ahead{1, 0, 0}, side = cross(out, ahead);
            SurfaceRef at{it, straight, 0, {4, 3}};
            const auto from = evaluate(surfaces, at).at;
            Vec3 tangent = ahead * std::cos(angle) + side * (std::sin(angle) * way);
            double gone;
            const auto end = travel(surfaces, at, tangent, turn, gone);
            const auto to = evaluate(surfaces, at).at;
            require(end == TraceEnd::Success && near(gone, turn, 1e-6) &&
                        near(to, from + Vec3{pitch, 0, 0}, 5e-5),
                    "one turn round a bar covers sqrt(p^2 + (2 pi r)^2)");
        }
    }
    // The straight pieces of the line stay close to the bar.
    trace(surfaces, {it, straight, 0, {4, 3}}, {.3, 1, 0}, 1, limits, path);
    double deepest = 0;
    for (std::size_t k = 1; k < path.count; ++k) {
        const auto m = (path.points[k].at + path.points[k - 1].at) * .5;
        deepest = std::max(deepest, .06 - std::hypot(m.y, m.z));
    }
    require(deepest <= limits.errorM * 1.02 && deepest > 0, "how deep the line cuts into the bar");
    trace(surfaces, {it, straight, 0, {0, 5}}, {-1, 0, 0}, 1, limits, path);
    require(path.end == TraceEnd::Boundary && path.closed == Closed::End && path.lengthM < 1e-9,
            "the bar's end");

    // One that grows thinner: straight along it the length is that of its slant.
    ShapeBuilder c;
    const auto cone = c.sweep(bar(0, 2, 9, .2, .05), {Role::Rib, u"cone"});
    const auto tapered = surfaces.add(c.finish());
    SurfaceRef at{tapered, cone, 0, {0, 2}};
    Vec3 tangent{1, 0, 0};
    double gone;
    require(travel(surfaces, at, tangent, std::hypot(2., .15) - 1e-4, gone) == TraceEnd::Success &&
                near(at.uv.x, 8, 1e-2) && near(at.uv.y, 2, 1e-3),
            "along a cone");
    // A geodesic of a cone keeps r * sin(angle to its lines).
    at = {tapered, cone, 0, {1, 2}};
    const auto start = evaluate(surfaces, at);
    const auto line = normalized(start.du);
    const auto round = normalized(cross(start.normal, line));
    tangent = line * std::cos(1.) + round * std::sin(1.);
    const double r0 = std::hypot(start.at.y, start.at.z);
    require(travel(surfaces, at, tangent, .8, gone) == TraceEnd::Success, "askew over a cone");
    const auto end = evaluate(surfaces, at);
    const double r1 = std::hypot(end.at.y, end.at.z);
    const double sine = length(cross(tangent, normalized(end.du)));
    require(near(r1 * sine, r0 * std::sin(1.), 2e-3), "it bends no more than the cone does");
}

/// A bar cut in two whose parts count their knots from elsewhere, joined edge by edge.
void joints(Count& require) {
    ShapeBuilder b;
    const auto left = b.sweep(bar(0, 2, 9, .06, .06), {Role::Rib, u"bar", 0, 0});
    auto plan = bar(2, 4, 9, .06, .06);
    std::ranges::rotate(plan.knots, plan.knots.begin() + 5);
    const auto right = b.sweep(plan, {Role::Rib, u"bar", 0, 1});
    b.joinCoincident();
    const auto shape = b.finish();
    require(shape->report.problems.empty() && shape->portals.size() >= 1 && shape->report.pairs == 16 &&
                shape->regions.size() == 1,
            "the ends of two bars that meet are one portal");
    Surfaces surfaces;
    const auto it = surfaces.add(shape);
    for (int k = 0; k < 32; ++k) {
        SurfaceRef at{it, left, 0, {6, k * .5}};
        const auto from = evaluate(surfaces, at);
        Vec3 tangent = normalized(Vec3{1, 0, 0} + cross(from.normal, {1, 0, 0}) * (k % 3 - 1));
        const auto first = tangent;
        double gone;
        const auto end = travel(surfaces, at, tangent, 1.5, gone);
        const double along = 1.5 * first.x;
        require(end == TraceEnd::Success && at.patch == right && near(gone, 1.5, 1e-6) &&
                    near(evaluate(surfaces, at).at.x, 1.5 + along, 1e-4) && near(tangent.x, first.x, 1e-4),
                "over the joint of two bars, wherever round them");
        require(travel(surfaces, at, tangent = -tangent, 1.5, gone) == TraceEnd::Success &&
                    at.patch == left && near(evaluate(surfaces, at).at, from.at, 1e-4),
                "and back");
    }
}

void instances(Count& require) {
    // Two plates, end to end, that slide apart.
    ShapeBuilder b;
    b.plane({{0, 0, 0}, {1, 0, 0}, {0, 0, 1}}, {{{0, 0}, {2, 0}, {2, 1}, {0, 1}}}, {Role::Floor, u"plate"});
    const auto shape = b.finish();
    Surfaces surfaces;
    const auto one = surfaces.add(shape), two = surfaces.add(shape, {{2, 0, 0}, 0});
    require(shape.use_count() == 3 && surfaces.shared(one) == surfaces.shared(two),
            "two instances share their shape");
    require(surfaces.contacts().size() == 1 && surfaces.contacts()[0].touching, "plates end to end touch");
    trace(surfaces, {one, 0, 0, {1, .4}}, {1, 0, 0}, 2, limits, path);
    require(path.end == TraceEnd::Success && path.at.instance == two && near(path.at.uv, Vec2{1, .4}, 1e-6),
            "from one instance to the other");
    const auto topology = surfaces.topology();
    surfaces.move(two, {{2.001, 0, 0}, 0});
    require(surfaces.topology() == topology && surfaces.contacts()[0].touching, "a hair apart still touches");
    surfaces.move(two, {{2.05, 0, 0}, 0});
    require(surfaces.topology() == topology + 1 && !surfaces.contacts()[0].touching,
            "further apart does not");
    trace(surfaces, {one, 0, 0, {1, .4}}, {1, 0, 0}, 2, limits, path);
    require(path.end == TraceEnd::Boundary && path.closed == Closed::Parted && path.at.instance == one,
            "parted");
    surfaces.move(two, {{2.001, 0, 0}, 0});
    require(!surfaces.contacts()[0].touching, "nor does it touch again before it is as close as before");
    surfaces.move(two, {{2, 0, 0}, 0});
    require(surfaces.contacts()[0].touching && surfaces.contacts().size() == 1, "back again");
    // Shifted along the edge, only the common part can be crossed; turned with it, all of it.
    surfaces.move(two, {{2, 0, .5}, 0});
    trace(surfaces, {one, 0, 0, {1, .4}}, {1, 0, 0}, 2, limits, path);
    require(path.end == TraceEnd::Boundary, "past the part that touches there is nothing");
    trace(surfaces, {one, 0, 0, {1, .7}}, {1, 0, 0}, 2, limits, path);
    require(path.end == TraceEnd::Success && near(path.at.uv, Vec2{1, .2}, 1e-6), "in it there is");
    surfaces.move(two, {{2, 0, 0}, -pi / 2});
    trace(surfaces, {one, 0, 0, {1, .4}}, {1, 0, 0}, 2, limits, path);
    require(path.end == TraceEnd::Success && path.at.instance == two && near(path.tangent, {1, 0, 0}, 1e-9) &&
                near(surfaces.placement(two).toLevel(evaluate(surfaces, path.at).at), {2, -1, .4}, 1e-6),
            "onto one that is turned: up it goes");
    surfaces.remove(two);
    require(!surfaces.valid(two) && surfaces.contacts().empty() && !evaluate(surfaces, path.at).valid,
            "taken away");
    const auto three = surfaces.add(shape);
    require(three.index == two.index && !surfaces.valid(two) && surfaces.valid(three),
            "another in its place is not taken for it");
    trace(surfaces, {two, 0, 0, {1, .4}}, {1, 0, 0}, 1, limits, path);
    require(path.end == TraceEnd::Invalid && path.lengthM == 0, "a place on what is gone");
}

void broken(Count& require) {
    // No radius, a triangle without an extent, three faces along one edge, a gap between what is joined.
    ShapeBuilder b;
    const auto line = b.sweep(bar(0, 1, 3, 0, 0), {});
    b.mesh({{{0, 0, 0}, {1, 0, 0}, {2, 0, 0}}, {{{0, 1, 2}}}}, {});
    const auto fan = b.mesh(
        {{{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {0, -1, 0}}, {{{0, 1, 2}}, {{0, 1, 3}}, {{1, 0, 4}}}},
        {});
    const auto a = b.plane({{0, 0, 0}, {1, 0, 0}, {0, 0, 1}}, {{{0, 0}, {1, 0}, {1, 1}, {0, 1}}}, {});
    const auto c =
        b.plane({{1.01, 0, 0}, {1, 0, 0}, {0, 0, 1}}, {{{0, 0}, {1, 0}, {1, 1}, {0, 1}}}, {.number = 1});
    require(!b.join(a, 1, c, 3), "edges a centimetre apart are not joined");
    const auto shape = b.finish();
    require(shape->report.problems.size() >= 4, "each of them is reported");
    Surfaces surfaces;
    const auto it = surfaces.add(shape);
    trace(surfaces, {it, line, 0, {1, 1}}, {1, 0, 0}, 1, limits, path);
    require(path.end == TraceEnd::Invalid, "nothing moves on a bar without a radius");
    trace(surfaces, {it, fan, 0, {.2, .2}}, {0, -1, 0}, 1, limits, path);
    require(path.end == TraceEnd::Boundary && path.closed == Closed::Invalid,
            "nor over an edge of three faces");
    trace(surfaces, {it, a, 0, {.5, .5}}, {1, 0, 0}, 1, limits, path);
    require(path.end == TraceEnd::Boundary && path.closed == Closed::Invalid, "nor over a gap");
    trace(surfaces, {it, a, 0, {.5, .5}}, {0, 0, 0}, 1, limits, path);
    require(path.end == TraceEnd::Invalid, "nor without a direction");
    trace(surfaces, {it, a, 0, {.5, .5}}, {0, 1, 0}, 1, limits, path);
    require(path.end == TraceEnd::Invalid, "nor into the surface");
    trace(surfaces, {it, 99, 0, {.5, .5}}, {1, 0, 0}, 1, limits, path);
    require(path.end == TraceEnd::Invalid, "nor on a patch there is not");
}

void picking(Count& require) {
    ShapeBuilder b;
    // A plate at the front with a window, a pane in it, a wall behind.
    const std::vector<Vec2> window{{2, 1}, {2, 3}, {4, 3}, {4, 1}};
    const auto front =
        b.plane({{0, 0, 0}, {0, 1, 0}, {1, 0, 0}},
                {{{0, 0}, {4, 0}, {4, 6}, {0, 6}}, {{1, 2}, {1, 4}, {3, 4}, {3, 2}}}, {Role::Front});
    const auto back =
        b.plane({{0, -1, 2}, {0, 1, 0}, {1, 0, 0}}, {{{0, 0}, {6, 0}, {6, 6}, {0, 6}}}, {Role::Rear});
    b.pane(window, .5);
    const auto rib = b.sweep(bar(1, 5, 5, .1, .1), {Role::Rib});
    const auto shape = b.finish();
    Surfaces surfaces;
    surfaces.add(shape);
    Vec3 from, way;
    constexpr double rise = .17632698, walk = 1. / 3;
    // What is drawn at y = Y lies at y = Y - walk + rise * z.
    pointerRay({1, 2 + walk}, rise, walk, from, way);
    auto hit = pick(surfaces, from, way);
    require(hit.hit && hit.ref.patch == front && near(evaluate(surfaces, hit.ref).at, {1, 2, 0}, 1e-9),
            "the front");
    pointerRay({3, 2 + walk}, rise, walk, from, way);
    hit = pick(surfaces, from, way);
    require(!hit.hit && hit.glass, "glass is not looked through");
    pointerRay({3, 2 + walk}, rise, walk, from, way);
    from = from + way; // from behind the pane
    from.x = 6.5;
    hit = pick(surfaces, from, way);
    require(!hit.hit && !hit.glass, "beside everything");
    const auto moved = surfaces.add(shape, {{100, 0, 0}, 0});
    pointerRay({105.5, 3.9 + walk}, rise, walk, from, way);
    hit = pick(surfaces, from, way);
    require(hit.hit && hit.ref.instance == moved && hit.ref.patch == front, "one that stands elsewhere");
    // The bar lies along y = 0 round z = 0: its near side is met first.
    pointerRay({2, walk - .03}, rise, walk, from, way);
    from = from - way;
    hit = pick(surfaces, from, way);
    const auto at = evaluate(surfaces, hit.ref);
    require(hit.hit && hit.ref.patch == rib && at.at.z < 0 && near(std::hypot(at.at.y, at.at.z), .1, 1e-4),
            "a bar in front of a plate");
    (void)back;
}

void cost(Count& require) {
    const auto shape = room();
    ShapeBuilder b;
    b.sweep(bar(0, 6, 60, .06, .05), {Role::Rib, u"bar"});
    Surfaces surfaces;
    const auto it = surfaces.add(shape), rib = surfaces.add(b.finish(), {{20, 0, 0}, 0});
    const auto before = allocations;
    for (int k = 0; k < 50; ++k) {
        trace(surfaces, {it, 0, 0, {2, 1}}, {1, 0, k * .01}, 3, limits, path);
        trace(surfaces, {rib, 0, 0, {5, 1}}, {1, k * .05, 0}, 2, limits, path);
    }
    require(allocations == before, "a move allocates nothing");
    require(path.count < Trace::capacity, "nor more points than it has");
}
} // namespace

int main() {
    Count require;
    planes(require);
    corners(require);
    vertices(require);
    bars(require);
    joints(require);
    instances(require);
    broken(require);
    picking(require);
    cost(require);
    std::printf("%d checks, %d failed\n", require.checks, require.failed);
    return require.failed ? 1 : 0;
}
