// BRANCH: a plant's side branches: where they leave and which way, how deep, long and fast they grow, that
// they keep to the surfaces, and that none of it changes the main stem.
#include "atlas/rhizome/experiment.hpp"
#include "atlas/rhizome/reference.hpp"
#include "atlas/rhizome/tests/common.hpp"
#include <chrono>
#include <cstdio>

namespace atlas::rhizome {
namespace {
using rz::BranchId;
using rz::Branching;
using rz::mainStem;
using rz::Plant;

bool sameLine(const Plant::Line& a, const Plant::Line& b) {
    return std::ranges::equal(a.points, b.points, [](const rz::TrailPoint& p, const rz::TrailPoint& q) {
        return p.patch == q.patch && p.alongM == q.alongM && p.at == q.at && p.normal == q.normal;
    });
}
bool same(const Plant& a, const Plant& b) {
    bool all = a.size() == b.size() && a.count().chances == b.count().chances;
    for (BranchId id = 0; all && id < a.size(); ++id) {
        const auto p = a.branch(id), q = b.branch(id);
        all = p.key == q.key && p.parent == q.parent && p.done == q.done && sameLine(a.line(id), b.line(id));
    }
    return all;
}
/// So many branches lie in many more places than one tip, also where a straight piece of the line lies as far
/// off its curve as it may, just where the cast is flat.
const double straightM = rz::WalkLimits{}.errorM;
std::vector<Plant::Line> linesOf(const Plant& plant) {
    std::vector<Plant::Line> out;
    for (BranchId id = 0; id < plant.size(); ++id) {
        out.push_back(plant.line(id));
    }
    return out;
}
/// @return The distance of a point from a line of its own frame, along the chords.
double fromLine(const Plant::Line& line, Vec3 at) {
    double nearest = 1e30;
    for (std::size_t k = 1; k < line.points.size(); ++k) {
        const auto a = line.points[k - 1].at.wide(), way = line.points[k].at.wide() - a;
        const double share =
            std::clamp(math::dot(at - a, way) / std::max(math::dot(way, way), 1e-18), 0., 1.);
        nearest = std::min(nearest, math::length(at - (a + way * share)));
    }
    return nearest;
}
/// What holds of every plant, wherever it grows.
void sound(Probe& t, const Plant& plant, const Scene& scene) {
    const auto& count = plant.count();
    const auto& set = plant.branching();
    t.is("every chance that was taken is a branch or was refused",
         count.taken == count.born + count.tooMany + count.noWay + count.noRoom);
    t.near("branches", double(plant.size()), double(count.born + 1), 0, "");
    std::set<std::uint64_t> keys;
    for (BranchId id = 1; id < plant.size(); ++id) {
        const auto branch = plant.branch(id);
        const auto line = plant.line(id);
        t.look(scene, branch.origin);
        t.is("no branch comes twice", keys.insert(branch.key).second);
        t.is("it is one order above what it grows from",
             branch.parent < id && branch.depth == plant.branch(branch.parent).depth + 1);
        t.atMost("order", branch.depth, set.depth, "");
        t.atMost("a branch is longer than it may be", (branch.lengthM - set.lengthH * H) * 1e6, 10, "um");
        t.atMost("from its origin to its parent's line", fromLine(plant.line(branch.parent), branch.at),
                 .003 * H, "m");
        if (!line.points.empty()) {
            t.atMost("from its origin to its own line", math::length(line.points[0].at.wide() - branch.at),
                     1e-4, "m");
        }
        for (std::size_t k = 1; k < line.points.size(); ++k) {
            const auto &a = line.points[k - 1], &b = line.points[k];
            t.is("it never jumps", math::length(b.at.wide() - a.at.wide()) <= b.alongM - a.alongM + 1e-3);
        }
    }
}
void report(Probe& t, const Plant& plant, const Scene& scene) {
    for (BranchId id = 0; id < plant.size(); ++id) {
        char label[48];
        std::snprintf(label, sizeof label, id == mainStem ? "main stem" : "#%u, order %d", id,
                      plant.branch(id).depth);
        t.keep(plant.line(id), scene, label);
    }
    const auto& count = plant.count();
    t.metric("side branches", double(count.born), "");
    t.metric("chances", double(count.chances), "");
    t.metric("refused by the surface", double(count.noWay), "");
    t.metric("refused by the limit", double(count.tooMany), "");
    t.metric("points of all lines", double(plant.points()), "");
}

/// B01: the main stem on its way to a goal, alone and in plants that can not branch.
void compatible(Probe& t) {
    auto& scene = t.scene("S1");
    const auto &from = t.anchor(scene, "P0"), &to = t.anchor(scene, "P7");
    const auto rules = t.preset("P01");
    rz::Growth alone;
    alone.setRules(rules);
    alone.setGoal(scene.surfaces, to.at);
    plant(t, alone, scene, from, from.towards);
    constexpr int ticks = 700;
    for (int k = 0; k < ticks; ++k) {
        alone.tick(scene.surfaces);
    }
    t.keep(alone, scene, "alone");
    t.metric("grown", alone.lengthM() / H, "H");
    struct Case {
        const char* what;
        Branching branching;
    };
    Plant plant;
    for (const auto& [what, branching] :
         {Case{"branching off", {.on = false, .probability = 1}},
          Case{"depth 0", {.on = true, .probability = 1, .depth = 0}},
          Case{"probability 0 %", {.on = true, .probability = 0}},
          Case{"one active tip", {.on = true, .probability = 1, .mostTips = 1}}}) {
        t.breathe();
        // What an earlier plant with branches left must be gone.
        plant.setRules(rules);
        plant.setBranching({.on = true, .spacingH = .3, .probability = 1, .depth = 2});
        plant.main().clearGoal();
        rhizome::plant(t, plant, scene, from, from.towards);
        for (int k = 0; k < 60; ++k) {
            plant.tick(scene.surfaces);
        }
        t.is("the plant before it had branches", plant.size() > 2);
        plant.setBranching(branching);
        plant.main().setGoal(scene.surfaces, to.at);
        rhizome::plant(t, plant, scene, from, from.towards);
        t.is("a reset leaves no line and no count", plant.size() == 1 && plant.points() <= 1 &&
                                                        plant.count().chances == 0 &&
                                                        plant.count().born == 0);
        for (int k = 0; k < ticks && plant.main().state() == GrowthState::Growing; ++k) {
            plant.tick(scene.surfaces);
        }
        const std::string with = std::string(", ") + what;
        t.is("the same line as alone" + with, sameLine(plant.line(mainStem), lineOf(alone)));
        t.is("the same end" + with,
             plant.main().state() == alone.state() && plant.main().lengthM() == alone.lengthM());
        t.is("no side branch" + with, plant.size() == 1 && plant.count().born == 0);
    }
    t.is("it gets to its goal", alone.state() == GrowthState::Reached);
}

/// B02: every whole multiple of the spacing once, at the angle, however fast the clock runs.
void spaced(Probe& t) {
    auto& scene = t.scene("S0");
    const auto& from = t.anchor(scene, "wall");
    Experiment run(std::shared_ptr<Scene>(&scene, [](Scene*) {}));
    auto rules = t.plain();
    rules.longestH = 3.1;
    run.setRules(rules);
    run.setBranching({.on = true,
                      .spacingH = .5,
                      .probability = 1,
                      .angleDeg = 45,
                      .lengthH = .25,
                      .depth = 1,
                      .mostTips = 16});
    run.speed = t.variant() == "5x" ? 5 : 1;
    t.is("it can be planted there", run.plant(from.at, {1, 0, 0}));
    for (int frame = 0; frame < 60 * 16 / int(run.speed); ++frame) {
        run.advance(1. / 60);
    }
    const auto& plant = run.plant();
    report(t, plant, scene);
    sound(t, plant, scene);
    t.near("length of the main stem", plant.main().lengthM(), 3.1 * H, 2e-5, "m");
    if (!t.near("side branches", double(plant.size() - 1), 6, 0, "")) {
        return;
    }
    const auto start = plant.line(mainStem).points.front().at.wide();
    for (BranchId id = 1; id < plant.size(); ++id) {
        const auto branch = plant.branch(id);
        t.near("origin " + std::to_string(id) + " along the stem", branch.onParentM / H, id * .5, 1e-9, "H");
        t.near("and over the wall", (branch.at.x - start.x) / H, branch.onParentM / H, 1e-6, "H");
        t.near("angle to the stem", std::acos(std::clamp(branch.towards.x, -1., 1.)) * degrees, 45, 1e-3,
               "deg");
        t.near("length of a branch", branch.lengthM, .25 * H, 2e-5, "m");
    }
}

/// B03: orders, lengths, speed, and fewer tips for a while.
void loaded(Probe& t) {
    auto& scene = t.scene("S0");
    const auto& from = t.anchor(scene, "wall");
    Plant plant;
    const auto rules = t.plain();
    plant.setRules(rules);
    Branching branching{.on = true,
                        .spacingH = .5,
                        .probability = 1,
                        .angleDeg = 42,
                        .lengthH = 2,
                        .speed = .5,
                        .depth = 2,
                        .mostTips = 12};
    plant.setBranching(branching);
    rhizome::plant(t, plant, scene, from, {1, 0, 0});
    const double pace = rules.rateH * H * rules.tickS;
    std::vector<double> before;
    std::array<int, 5> orders{};
    const auto tick = [&](int limit) {
        before.assign(plant.size(), 0);
        for (BranchId id = 0; id < plant.size(); ++id) {
            before[id] = plant.branch(id).lengthM;
        }
        plant.tick(scene.surfaces);
        int grew = 0;
        for (BranchId id = 0; id < plant.size(); ++id) {
            const auto branch = plant.branch(id);
            const double more = branch.lengthM - (id < before.size() ? before[id] : 0);
            grew += more > 0;
            if (id == mainStem) {
                t.near("the stem's step", more, pace, 1e-9, "m");
            } else if (more > 0 && !branch.done) {
                t.near("a branch's step, of order " + std::to_string(branch.depth), more, pace / 2, 1e-9,
                       "m");
            }
            t.atMost("no tip jumps", more, (id == mainStem ? 1 : .5) * pace + 1e-9, "m");
        }
        t.atMost("tips that grow at once", grew, limit, "");
        return grew;
    };
    int most = 0;
    for (int k = 0; k < 220; ++k) {
        most = std::max(most, tick(12));
        if (k % 32 == 0) {
            t.breathe();
        }
    }
    t.near("most tips at once", most, 12, 0, "");
    const auto size = plant.size();
    branching.mostTips = 3;
    plant.setBranching(branching);
    for (int k = 0; k < 15; ++k) {
        t.near("tips with room for three", tick(3), 3, 0, "");
    }
    t.is("none comes while others wait", plant.size() == size);
    branching.mostTips = 12;
    plant.setBranching(branching);
    t.atLeast("tips with room for twelve again", tick(12), 4, "");
    for (int k = 0; k < 60; ++k) {
        tick(12);
    }
    for (BranchId id = 1; id < plant.size(); ++id) {
        ++orders[std::size_t(plant.branch(id).depth)];
    }
    t.atLeast("branches of order 1", orders[1], 5, "");
    t.atLeast("branches of order 2", orders[2], 5, "");
    t.near("branches of order 3", orders[3], 0, 0, "");
    report(t, plant, scene);
    sound(t, plant, scene);
}

/// On until nothing grows any more. @return Whether that comes.
bool grownOut(Probe& t, Plant& plant, const Scene& scene, int ticks) {
    for (int k = 0; k < ticks && plant.growing() > 0; ++k) {
        plant.tick(scene.surfaces);
        if (k % 32 == 0) {
            t.breathe();
        }
    }
    return plant.growing() == 0;
}

/// B04: what is built. The stem goes along a rib, through a joint, over a platform, past glass, and to a goal
/// it can not reach; whatever it puts out keeps to the surfaces and comes to an end.
void built(Probe& t) {
    const std::string_view kind = t.variant();
    Plant plant;
    const Branching branching{
        .on = true, .spacingH = .35, .probability = 1, .lengthH = 1.6, .depth = 2, .mostTips = 24};
    plant.setBranching(branching);
    if (kind == "past a pane") { // known by formula: the stem runs 1 cm below a hole with glass in it
        auto& scene = t.scene("S0");
        auto from = t.anchor(scene, "holed");
        const auto place = rz::projectAny(scene.surfaces.shape(from.at.instance), {1, -1.99, 0}, .01);
        from.at = {from.at.instance, place.patch, place.cursor, place.uv};
        auto rules = t.plain();
        rules.longestH = 4.5;
        plant.setRules(rules);
        plant.setBranching(
            {.on = true, .spacingH = .2, .probability = 1, .lengthH = .5, .depth = 1, .mostTips = 24});
        rhizome::plant(t, plant, scene, from, {1, 0, 0});
        t.is("all of it comes to an end", grownOut(t, plant, scene, 600));
        int beside = 0, up = 0;
        for (BranchId id = 0; id < plant.size(); ++id) {
            const auto branch = plant.branch(id);
            if (id != mainStem && branch.at.x > 4 && branch.at.x < 6) {
                ++beside;
                t.look(scene, branch.origin);
                t.is("beside the pane it leaves to the other side", branch.towards.y > 0);
            } else if (id != mainStem) {
                up += branch.towards.y < 0;
            }
            const auto points = plant.line(id).points;
            for (std::size_t k = 1; k < points.size(); ++k) {
                const auto a = points[k - 1].at.wide(), way = points[k].at.wide() - a;
                for (int q = 0; q <= 20; ++q) {
                    const auto at = a + way * (q / 20.);
                    t.is("nothing grows on the glass",
                         !(at.x > 4.001 && at.x < 5.999 && at.y > -3.999 && at.y < -2.001));
                }
            }
        }
        t.atLeast("branches beside the pane", beside, 4, "");
        t.atLeast("away from it some leave upwards", up, 1, "");
        report(t, plant, scene);
        sound(t, plant, scene);
        return;
    }
    auto& scene = t.scene("S1");
    auto rules = t.preset("P01");
    std::shared_ptr<const Reference> glazed;
    bool ended = true;
    if (kind == "inner platform") {
        const auto place = ledgeOf(scene);
        rules = t.plain();
        rules.goal = 1;
        plant.setRules(rules);
        plant.main().setGoal(scene.surfaces, place.top);
        rhizome::plant(t, plant, scene, {place.above, {}, {}}, {0, 1, 0});
        for (const auto& goal : {place.top, place.under, place.below}) {
            plant.main().setGoal(scene.surfaces, goal);
            for (int k = 0; k < 400 && plant.main().state() == GrowthState::Growing; ++k) {
                plant.tick(scene.surfaces);
            }
            t.is("the stem gets over the platform", plant.main().state() == GrowthState::Reached);
        }
        ended = grownOut(t, plant, scene, 600);
        againstCast(t, linesOf(plant), scene, place.thing->name, straightM, .005);
    } else {
        const bool far = kind == "goal out of reach";
        auto from = t.anchor(scene, far ? "P0" : kind == "through a joint" ? "P2" : "P1");
        if (kind == "window with panes") {
            auto again = t.library().recast(0, true);
            glazed = again.reference;
            Scene alone; // only to find its places by name
            alone.add(again.shape);
            findAnchors(alone, Library::mainRoom);
            from = t.anchor(alone, "P1");
            from.at.instance = scene.add(std::move(again.shape), {{200, 0, 0}, 0});
        }
        rules.longestH = 8;
        if (far) {
            rules.goalH = -1; // no place is near enough
            rules.longestH = 100;
        }
        plant.setRules(rules);
        if (far) {
            plant.main().setGoal(scene.surfaces, t.anchor(scene, "P7").at);
        }
        rhizome::plant(t, plant, scene, from, from.towards);
        for (int k = 0; k < 1500 && plant.main().state() == GrowthState::Growing; ++k) {
            plant.tick(scene.surfaces);
            if (k % 32 == 0) {
                t.breathe();
            }
        }
        t.event("the stem ends " + std::string(nameOf(plant.main().state())) + ": " +
                std::string(nameOf(plant.main().cause())));
        t.metric("the stem", plant.main().lengthM() / H, "H");
        if (far) {
            t.is("the stem gives up", plant.main().state() != GrowthState::Reached);
        }
        // That the stem has stopped is nothing to the others.
        const std::vector<BranchId> open(plant.open().begin(), plant.open().end());
        std::vector<double> was;
        for (const auto id : open) {
            was.push_back(plant.branch(id).lengthM);
        }
        for (int k = 0; k < 5; ++k) {
            plant.tick(scene.surfaces);
        }
        for (std::size_t k = 0; k < open.size(); ++k) {
            const auto branch = plant.branch(open[k]);
            t.is("its branches grow on without it", branch.done || branch.held || branch.lengthM > was[k]);
        }
        t.atLeast("branches that still grew when the stem stopped", double(open.size()), 1, "");
        ended = grownOut(t, plant, scene, 600);
        if (glazed) {
            const auto lines = linesOf(plant);
            t.onSurface(lines, scene, *glazed, [](Role role) { return offCast(role) + straightM; });
            for (const auto& line : lines) {
                clearOfOpenings(t, line, scene, *glazed);
            }
        } else {
            againstCast(t, linesOf(plant), scene, Library::mainRoom, straightM, .005);
        }
    }
    t.is("all of it comes to an end", ended);
    t.atLeast("side branches", double(plant.size() - 1), 4, "");
    report(t, plant, scene);
    sound(t, plant, scene);
}

/// B05: the same plant at any frame rate, and what a tick of it costs.
void repeated(Probe& t) {
    auto& scene = t.scene("S1");
    const auto& from = t.anchor(scene, "P0");
    const std::shared_ptr<Scene> here(&scene, [](Scene*) {});
    const auto rules = t.preset("P01");
    if (t.variant() == "frame rates") {
        Experiment first(here), second(here);
        for (auto* run : {&first, &second}) {
            run->setRules(rules);
            run->setBranching({.on = true});
            t.is("it can be planted there", run->plant(from.at, from.towards));
        }
        for (int frame = 0; frame < 60 * 30; ++frame) {
            first.advance(1. / 30);
        }
        for (int frame = 0; frame < 60 * 120; ++frame) {
            second.advance(1. / 120);
        }
        report(t, first.plant(), scene);
        sound(t, first.plant(), scene);
        t.near("ticks of a minute", double(first.plant().count().ticks), 600, 0, "");
        t.atLeast("side branches", double(first.plant().size() - 1), 5, "");
        t.is("the same plant at 30 and at 120 frames per second", same(first.plant(), second.plant()));
        second.reset();
        for (int frame = 0; frame < 60 * 60; ++frame) {
            second.advance(1. / 60);
        }
        t.is("and after a reset", same(first.plant(), second.plant()));
        return;
    }
    const int limit = std::stoi(t.variant().substr(t.variant().find(' ') + 1));
    // Chances enough for as many tips as may be.
    const Branching branching{.on = true,
                              .spacingH = .1,
                              .probability = 1,
                              .lengthH = 6,
                              .speed = 1,
                              .depth = 4,
                              .mostTips = limit};
    Plant plant;
    std::vector<double> times, line, active;
    double full = 0;
    std::size_t bytes = 0;
    std::uint64_t moves = 0, ticks = 0, behind = 0;
    for (int seed = 0; seed < 8; ++seed) {
        auto own = rules;
        own.seed = t.seed() + std::uint64_t(seed);
        plant.setRules(own);
        plant.setBranching(branching);
        bytes = std::max(bytes, plant.bytes());
        line.assign(300, 1e30);
        // As in PERF-03: the ticks are the same every time, so the quickest of three is what they cost.
        for (int time = 0; time < 3; ++time) {
            t.breathe();
            rhizome::plant(t, plant, scene, from, from.towards);
            for (auto& spent : line) {
                const auto began = std::chrono::steady_clock::now();
                plant.tick(scene.surfaces);
                spent = std::min(
                    spent, std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - began)
                               .count());
                if (time == 0) {
                    active.push_back(plant.growing());
                    full += plant.growing() == limit;
                }
            }
        }
        if (seed > 0) { // the first warms the caches
            times.insert(times.end(), line.begin(), line.end());
        }
        const auto cost = plant.cost();
        moves += cost.moves;
        ticks += plant.count().ticks;
        behind += plant.count().behind;
        t.atMost("tips at once", *std::ranges::max_element(active), limit, "");
    }
    std::ranges::sort(times);
    std::ranges::sort(active);
    const auto at = [](const std::vector<double>& of, double share) {
        return of[std::size_t(share * double(of.size() - 1))];
    };
    t.metric("p95 of a tick", at(times, .95), "us");
    t.metric("median", at(times, .5), "us");
    t.metric("longest", times.back(), "us");
    t.metric("tips that grew, median", at(active, .5), "");
    t.metric("tips that grew, most", active.back(), "");
    t.metric("ticks with as many as may", 100 * full / double(active.size()), "%");
    t.metric("moves by tick", double(moves) / double(std::max<std::uint64_t>(ticks, 1)), "");
    t.metric("ticks whose moves did not do for all", double(behind), "");
    t.metric("memory held for lines", double(bytes) / 1024, "KB");
    report(t, plant, scene);
    sound(t, plant, scene);
    t.is("no memory is taken while it grows", plant.bytes() == bytes);
    t.near("most tips at once", active.back(), limit, 0, "");
    t.atMost("p95 of a tick", at(times, .95), 100. * limit, "us");
}
} // namespace

void addBranching(std::vector<TestSpec>& all) {
    all.push_back({.id = "B01",
                   .group = "BRANCH",
                   .title = "The main stem is none the wiser",
                   .expects = "The line it grows alone, without a branch: off, depth 0, 0 %, one active tip",
                   .scene = "S1",
                   .run = compatible});
    all.push_back(
        {.id = "B02",
         .group = "BRANCH",
         .title = "Spacing and angle",
         .expects = "Six branches on 3.1 H, one at every .5 H, at 45 degrees, none twice or left out",
         .scene = "S0",
         .variants = {"1x", "5x"},
         .run = spaced});
    all.push_back({.id = "B03",
                   .group = "BRANCH",
                   .title = "Depth, speed and fewer tips",
                   .expects = "Two orders and no third, 2 H at most, half as fast; held tips never jump",
                   .scene = "S0",
                   .run = loaded});
    all.push_back(
        {.id = "B04",
         .group = "BRANCH",
         .title = "On what is built",
         .expects = "A side that is there or none; nothing through metal or glass, and all of it ends",
         .scene = "S1",
         .variants = {"window rib", "through a joint", "inner platform", "past a pane", "window with panes",
                      "goal out of reach"},
         .run = built});
    all.push_back({.id = "B05",
                   .group = "BRANCH",
                   .title = "The same again, and its cost",
                   .expects = "The same branches at any frame rate; what a tick costs with so many tips",
                   .scene = "S1",
                   .variants = {"frame rates", "limit 1", "limit 12", "limit 64"},
                   .run = repeated});
}
} // namespace atlas::rhizome
