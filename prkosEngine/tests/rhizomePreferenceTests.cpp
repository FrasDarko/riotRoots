// What a plant prefers: how well a surface shows, how full a place is, and that both only shift what it
// chooses. With both at 0 it is the plant it was, no surface is closed by them, and nothing takes memory
// while it grows.
#include "prkos/rhizome/plant.hpp"
#include "rhizomeBodies.hpp"
#include "testing/allocations.hpp"
#include "testing/require.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <vector>

using namespace prkos::rhizome;
using prkos::testing::allocations;
using prkos::testing::Count;

namespace {
constexpr double H = 1.75, width = 14, depth = 3.8, pi = std::numbers::pi;

bool near(double a, double b, double tolerance) {
    return std::abs(a - b) <= tolerance;
}
/// A room without side walls under a slab half a metre thick: roof, front of the slab, underside, rear wall,
/// floor.
enum Part : std::uint32_t { Roof, Front, Under, Back, Ground };
std::shared_ptr<const Shape> stage() {
    const auto rectangle = [](double w, double h) {
        return std::vector<std::vector<Vec2>>{{{0, 0}, {w, 0}, {w, h}, {0, h}}};
    };
    ShapeBuilder b;
    b.plane({{0, -3.5, 0}, {1, 0, 0}, {0, 0, 1}}, rectangle(width, depth), {Role::Outside, u"roof"});
    b.plane({{0, -3, 0}, {1, 0, 0}, {0, -1, 0}}, rectangle(width, .5), {Role::Front, u"slab"});
    b.plane({{width, -3, 0}, {-1, 0, 0}, {0, 0, 1}}, rectangle(width, depth), {Role::Ceiling, u"room"});
    b.plane({{0, 0, depth}, {1, 0, 0}, {0, -1, 0}}, rectangle(width, 3), {Role::Rear, u"room"});
    b.plane({{0, 0, 0}, {1, 0, 0}, {0, 0, 1}}, rectangle(width, depth), {Role::Floor, u"room"});
    b.joinCoincident();
    return b.finish();
}
void run(Plant& plant, const Surfaces& surfaces, int ticks) {
    for (int k = 0; k < ticks; ++k) {
        plant.tick(surfaces);
    }
}
bool samePlant(const Plant& a, const Plant& b) {
    bool same = a.size() == b.size();
    for (BranchId id = 0; same && id < a.size(); ++id) {
        const auto x = a.line(id), y = b.line(id);
        same = std::ranges::equal(x.points, y.points, [](const TrailPoint& p, const TrailPoint& q) {
            return p.patch == q.patch && p.alongM == q.alongM && p.at == q.at && p.normal == q.normal;
        });
    }
    return same;
}
/// Of all that has grown, the share on one patch.
double shareOn(const Plant& plant, std::uint32_t patch) {
    double on = 0, all = 0;
    for (BranchId id = 0; id < plant.size(); ++id) {
        const auto line = plant.line(id);
        for (const auto& page : line.pages) {
            const auto points = line.points.subspan(page.first, page.count);
            for (std::size_t k = 1; k < points.size(); ++k) {
                const double more = double(points[k].alongM) - points[k - 1].alongM;
                all += more;
                on += points[k - 1].patch == patch ? more : 0;
            }
        }
    }
    return on / std::max(all, 1e-9);
}

/// What surfaces are worth, and that it does not depend on how they are cut up.
void showing(Count& require) {
    Appeal appeal;
    const Vec3 back{0, 0, 3.8}, front{0, 0, 0}, out{0, 0, -1}, up{0, -1, 0}, down{0, 1, 0}, side{1, 0, 0};
    const auto worth = [&](Role role, Vec3 at, Vec3 normal, Exposure what) {
        const auto of = appeal.at(role, at, normal);
        require(of.what == what, std::string("told what it is: ") + std::string(nameOf(what)) + ", not " +
                                     std::string(nameOf(of.what)));
        require(of.worth >= 0 && of.worth <= 1, "from 0 to 1");
        return of.worth;
    };
    const std::array order{
        worth(Role::Rear, back, out, Exposure::RearWall),
        worth(Role::Frame, back, out, Exposure::Frame),
        worth(Role::Rib, back, out, Exposure::Rib),
        worth(Role::Wall, back, normalized(out + side * .7), Exposure::Cove),
        worth(Role::Front, front, out, Exposure::Front),
        worth(Role::Ceiling, back, down, Exposure::Underside),
        worth(Role::Floor, back, up, Exposure::Top),
        worth(Role::Outside, back, up, Exposure::Roof),
        worth(Role::Wall, front, side, Exposure::Side),
        worth(Role::Rib, back, {0, 0, 1}, Exposure::Hidden),
    };
    for (std::size_t k = 1; k < order.size(); ++k) {
        require(order[k] < order[k - 1], "in the order of their weights, number " + std::to_string(k));
    }
    require(order.front() > .97 && order.back() <= .2, "a rear wall is worth all, a back next to nothing");
    require(appeal.at(Role::Outside, back, down).what == Exposure::Hidden, "nobody sees a house from below");
    require(appeal.at(Role::Ceiling, front, normalized(down + out)).worth < .6,
            "the rounding before a ceiling is no front of its own");
    require(appeal.at(Role::Panel, back, side).what == Exposure::Other, "what is not known is said to be so");
    double last = appeal.at(Role::Frame, back, out).worth;
    for (int k = 1; k <= 180; ++k) { // all the way round to its back
        const double a = k * pi / 180,
                     now = appeal.at(Role::Frame, back, {std::sin(a), 0, -std::cos(a)}).worth;
        require(std::abs(now - last) < .03 && now <= last + 1e-9, "without a step on the way round");
        last = now;
    }

    // What lies beyond the edges of a shape.
    Surfaces surfaces;
    const auto it = surfaces.add(stage());
    const auto& shape = surfaces.shape(it);
    appeal.ready(surfaces, it);
    for (std::uint32_t p = 0; p < shape.portals.size(); ++p) {
        const auto& portal = shape.portals[p];
        const int under = portal.patch[0] == Under ? 0 : 1;
        if (portal.patch[std::size_t(under)] == Under && portal.patch[std::size_t(1 - under)] == Front) {
            require(appeal.over(it, p, under) > .75 && appeal.over(it, p, under) < .9,
                    "from the front over the underside lies the rear wall, a little way off");
            require(appeal.over(it, p, 1 - under) < appeal.over(it, p, under),
                    "and nothing such the other way");
        }
    }
    const double here = appeal.bestAround(it, Front);
    const auto before = allocations();
    appeal.ready(surfaces, it);
    surfaces.move(it, {{3, 0, 0}, 0});
    appeal.ready(surfaces, it);
    require(appeal.bestAround(it, Front) == here, "moved aside it shows as before");
    surfaces.move(it, {{0, 0, -8}, 0});
    appeal.ready(surfaces, it);
    require(appeal.bestAround(it, Front) < here && allocations() == before,
            "and moved before the characters less, without taking memory");
}

/// The table of cells by itself.
void counting(Count& require) {
    Occupancy cells;
    const Instance it{0, 1}, other{0, 2};
    const Vec3 up{0, -1, 0}, down{0, 1, 0};
    require(cells.fullness(it, 0, {}, up) == 0 && cells.bytes() == 0, "it holds nothing before it is needed");
    cells.reserve(H);
    const auto before = allocations();
    const double c = cells.cellM();
    require(near(c, .2 * H, 1e-12) && cells.bytes() >= Occupancy::slots * 24,
            "a cell is a fifth of her height");

    cells.add(it, 0, {.03, 0, .03}, {.03 + 10 * c, 0, .03}, up, 10 * c);
    require(near(cells.lengthM(), 10 * c, 1e-5) && cells.used() == 11, "a long piece counts where it passes");
    require(near(cells.lengthAt(it, 0, {.03 + 5 * c, 0, .03}, up), c, 1e-5) &&
                cells.fullness(it, 0, {.03 + 5 * c, 0, .03}, up) < 1e-5 && cells.repeatedM() < 1e-5,
            "once across is no crowd");
    require(cells.lengthAt(it, 0, {.03 + 5 * c, 0, .03}, down) == 0,
            "the other side of a thin plate is another");
    require(cells.lengthAt(it, 1, {.03 + 5 * c, 0, .03}, up) == 0, "so is another region");
    require(cells.lengthAt(other, 0, {.03 + 5 * c, 0, .03}, up) == 0,
            "and what took the place of what it was on");
    for (int k = 0; k < 3; ++k) {
        cells.add(it, 0, {.03 + (10 - 10 * (k % 2 == 0 ? 0 : 1)) * c, 0, .03},
                  {.03 + 10 * (k % 2 == 0 ? 0 : 1) * c, 0, .03}, up, 10 * c);
    }
    require(near(cells.fullness(it, 0, {.03 + 5 * c, 0, .03}, up), 1, 1e-4), "four times across is full");
    require(cells.repeatedM() > 26 * c && cells.repeatedM() < 30 * c, "three of the four count as again");
    const double held = cells.lengthM();
    cells.add(it, 0, {}, {0, 0, 1}, up, 0);
    require(cells.lengthM() == held, "no length, no trace");

    cells.clear();
    require(cells.used() == 0 && cells.lengthM() == 0, "cleared it is empty");
    // More than fits.
    for (int k = 0; k < 13000; ++k) {
        const Vec3 at{(k % 100) * c, 0, double(k / 100) * c};
        cells.add(it, 0, at, at + Vec3{c / 8, 0, 0}, up, c * 2);
    }
    require(cells.overflowed() && cells.used() <= Occupancy::most && cells.used() > Occupancy::most * 9 / 10,
            "when it is full it says so");
    require(near(cells.lengthAt(it, 0, {}, up), 2 * c, 1e-5) &&
                cells.fullness(it, 0, {99 * c, 0, 500 * c}, up) == 0,
            "it knows what it knew, and nothing of the rest");
    cells.add(it, 0, {}, {c / 8, 0, 0}, up, c);
    require(near(cells.lengthAt(it, 0, {}, up), 3 * c, 1e-5), "and goes on counting there");
    require(allocations() == before, "all without taking memory again");
}

constexpr Branching bushy{
    .on = true, .spacingH = .4, .probability = .6, .lengthH = 3, .depth = 2, .mostTips = 24};
GrowthRules lively(std::uint64_t seed) {
    GrowthRules rules;
    rules.rateH = 1;
    rules.seed = seed;
    return rules;
}

/// With both at 0 nothing changes; what is on is counted right, whenever that begins.
void neutral(Count& require) {
    Surfaces surfaces;
    const auto it = surfaces.add(stage());
    const SurfaceRef from{it, Under, 0, {7, 1}};
    const auto grown = [&](std::uint64_t seed, const Preferences& preferences, bool watched) {
        Plant plant;
        plant.setRules(lively(seed));
        plant.setBranching(bushy);
        plant.setPreferences(preferences);
        plant.watchCells(surfaces, watched);
        plant.plant(surfaces, from, {1, 0, 0});
        run(plant, surfaces, 250);
        return plant;
    };
    for (const std::uint64_t seed : {1, 2, 3}) {
        Plant bare;
        bare.setRules(lively(seed));
        bare.setBranching(bushy);
        bare.plant(surfaces, from, {1, 0, 0});
        run(bare, surfaces, 250);
        require(bare.size() > 10 && samePlant(bare, grown(seed, {}, false)),
                "with both at 0 it is the plant it was");
        auto watched = grown(seed, {}, true);
        require(samePlant(bare, watched), "also while its cells are counted to be shown");
        require(!samePlant(bare, grown(seed, {1, 0}, false)) && !samePlant(bare, grown(seed, {0, 1}, false)),
                "either one makes another of it");
        require(samePlant(grown(seed, {.8, .6}, false), grown(seed, {.8, .6}, true)),
                "looking on changes nothing");

        const auto& cells = watched.habitat().cells;
        double all = 0;
        for (BranchId id = 0; id < watched.size(); ++id) {
            all += watched.branch(id).lengthM;
        }
        require(watched.counting() && near(cells.lengthM(), all, 1e-3 * all),
                "all that has grown is in the cells");
        const auto used = cells.used();
        const double length = cells.lengthM(), again = cells.repeatedM();
        watched.watchCells(surfaces, false);
        require(!watched.counting(), "nobody asks for them any more");
        watched.watchCells(surfaces, true);
        require(watched.counting() && std::abs(int(used) - int(cells.used())) <= 2 &&
                    near(length, cells.lengthM(), 1e-3 * length) &&
                    near(again, cells.repeatedM(), 5e-3 * length),
                "counted anew from its lines they say the same");
    }
}

/// What the two are for.
void effect(Count& require) {
    Surfaces surfaces;
    const auto it = surfaces.add(stage());
    double shown[2]{}, again[2]{};
    for (std::uint64_t seed = 1; seed <= 8; ++seed) {
        for (const int on : {0, 1}) {
            Plant plant;
            plant.setRules(lively(seed));
            plant.setPreferences({double(on), 0});
            plant.plant(surfaces, {it, Roof, 0, {7, 1.5}}, {1, 0, 0});
            run(plant, surfaces, 400);
            shown[on] += shareOn(plant, Back) / 8;
            plant.setPreferences({0, double(on)});
            plant.watchCells(surfaces, true);
            plant.plant(surfaces, {it, Back, 0, {7, 1.5}}, {1, 0, 0});
            run(plant, surfaces, 800);
            again[on] += plant.habitat().cells.repeatedM() / plant.habitat().cells.lengthM() / 8;
        }
    }
    require(shown[1] > .2 && shown[1] > 2 * shown[0], "from the roof more of it gets to the rear wall");
    require(again[1] < .9 * again[0], "and less of it lies where there was some");
    std::printf("  on the rear wall %.0f %% > %.0f %%, over itself %.0f %% > %.0f %%\n", 100 * shown[0],
                100 * shown[1], 100 * again[0], 100 * again[1]);

    // Changed under way: what has grown stays.
    Plant plant, other;
    for (auto* p : {&plant, &other}) {
        p->setRules(lively(4));
        p->plant(surfaces, {it, Roof, 0, {7, 1.5}}, {1, 0, 0});
        run(*p, surfaces, 50);
    }
    const std::vector<TrailPoint> grown(plant.line(mainStem).points.begin(),
                                        plant.line(mainStem).points.end());
    plant.setPreferences({1, 1});
    require(plant.line(mainStem).points.size() == grown.size(), "a change of mind takes nothing back");
    run(plant, surfaces, 150);
    run(other, surfaces, 150);
    const auto now = plant.line(mainStem).points;
    require(now.size() > grown.size() &&
                std::equal(grown.begin(), grown.end() - 1,
                           now.begin(), // its last piece may have grown longer
                           [](const TrailPoint& a, const TrailPoint& b) { return a.at == b.at; }) &&
                !samePlant(plant, other),
            "it counts from there on");
}

/// Nothing is closed by them, and a screw is no loop.
void noObstacle(Count& require) {
    Surfaces surfaces;
    const auto it = surfaces.add(stage());
    const SurfaceRef wall{it, Back, 0, {7, 1.5}}, roof{it, Roof, 0, {6, 2}};
    for (const std::uint64_t seed : {1, 2, 3, 4, 5, 6}) {
        Plant plant;
        plant.setRules(lively(seed));
        plant.setPreferences({1, 1});
        plant.plant(surfaces, wall, {1, 0, 0});
        plant.main().setGoal(surfaces, roof);
        run(plant, surfaces, 600);
        require(plant.main().state() == GrowthState::Reached && plant.main().lengthM() < 20,
                "over underside, front and roof it gets to a goal all the same");
        // One it would have to leave the good wall for, though it wants to stay.
        const int left = int(plant.main().cost().searches);
        plant.setPreferences({.5, 1});
        plant.main().setGoal(surfaces, {it, Ground, 0, {2, .5}});
        run(plant, surfaces, 600);
        require(plant.main().state() == GrowthState::Reached && int(plant.main().cost().searches) <= left + 3,
                "and to the next");
    }
    // One it never quite reaches still puts it to sleep.
    Plant plant;
    auto never = lively(3);
    never.goalH = -1;
    plant.setRules(never);
    plant.setPreferences({1, 1});
    plant.plant(surfaces, roof, {1, 0, 0});
    plant.main().setGoal(surfaces, wall);
    run(plant, surfaces, 3000);
    require(plant.main().state() == GrowthState::Dormant && plant.main().cause() == Cause::NoHeadway,
            "going round without headway comes to an end");

    ShapeBuilder b;
    b.sweep(bar(0, 24, 97, .06, .06), {Role::Rib, u"bar"});
    const auto rod = surfaces.add(b.finish(), {{0, 30, 0}, 0});
    for (const int hand : {1, -1}) {
        double pitch[2]{}, turns[2]{};
        for (const int on : {0, 1}) {
            Plant screw;
            screw.setRules({.rateH = .5,
                            .ahead = .1,
                            .structure = .1,
                            .wrap = .9,
                            .organic = 0,
                            .spiralH = .5,
                            .hand = hand});
            screw.setPreferences({double(on), double(on)});
            screw.plant(surfaces, {rod, 0, 0, {4, 3}}, {1, 0, 0});
            run(screw, surfaces, 150);
            const auto points = screw.line(mainStem).points;
            for (std::size_t k = 1; k < points.size(); ++k) {
                const auto a = points[k - 1].at.wide(), c = points[k].at.wide();
                turns[on] += std::remainder(std::atan2(c.z, c.y) - std::atan2(a.z, a.y), 2 * pi) / (2 * pi);
            }
            pitch[on] = (points.back().at.wide().x - points.front().at.wide().x) / std::abs(turns[on]);
        }
        require(turns[1] * hand > 6 && near(pitch[1], .5 * H, .2) && near(pitch[1], pitch[0], .15),
                "it winds on round a thin rib, as steeply as before");
    }
}

/// Memory is taken before it grows.
void memory(Count& require) {
    Surfaces surfaces;
    const auto it = surfaces.add(stage());
    Plant plant;
    plant.setRules(lively(7));
    plant.setBranching(bushy);
    plant.setPreferences({.8, .6});
    plant.watchCells(surfaces, true);
    plant.plant(surfaces, {it, Roof, 0, {7, 1.5}}, {1, 0, 0});
    const auto before = allocations();
    run(plant, surfaces, 400);
    require(plant.size() > 10 && allocations() == before, "it grows and branches without taking memory");
    plant.setPreferences({0, 1});
    plant.setPreferences({1, 0});
    plant.main().setGoal(surfaces, {it, Back, 0, {2, 1}});
    const auto routed = allocations();
    run(plant, surfaces, 100);
    require(allocations() == routed, "nor for a change of mind");
    // What it lies on is taken away.
    plant.setPreferences({1, 1});
    surfaces.remove(it);
    surfaces.add(stage());
    run(plant, surfaces, 3);
    require(plant.habitat().cells.used() == 0 && plant.counting(), "cells of what is gone are gone as well");
}
} // namespace

int main() {
    Count require;
    showing(require);
    counting(require);
    neutral(require);
    effect(require);
    noObstacle(require);
    memory(require);
    std::printf("%d checks, %d failed\n", require.checks, require.failed);
    return require.failed ? 1 : 0;
}
