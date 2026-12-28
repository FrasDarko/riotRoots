// A plant on small surfaces: where it branches, which way, how far and how fast, what happens when its
// settings change under way, and that its main stem is none the wiser.
#include "prkos/rhizome/plant.hpp"
#include "rhizomeBodies.hpp"
#include "testing/allocations.hpp"
#include "testing/require.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

using namespace prkos::rhizome;
using prkos::testing::allocations;
using prkos::testing::Count;

namespace {
constexpr double H = 1.75, rate = .25 * H, tickS = .1;

bool near(double a, double b, double tolerance) {
    return std::abs(a - b) <= tolerance;
}
/// A floor so wide that nothing comes near its edges.
Instance field(Surfaces& surfaces) {
    ShapeBuilder b;
    b.plane({{0, 0, 0}, {1, 0, 0}, {0, 0, 1}}, {{{0, 0}, {200, 0}, {200, 200}, {0, 200}}},
            {Role::Floor, u"field"});
    return surfaces.add(b.finish());
}
/// Nothing pulls but to go on.
GrowthRules straight(std::uint64_t seed = 37) {
    GrowthRules r;
    r.ahead = 1;
    r.structure = r.climb = r.wrap = r.organic = 0;
    r.wideTurnDeg = r.fineTurnDeg = 0;
    r.seed = seed;
    return r;
}
SurfaceRef middle(Instance it) {
    return {it, 0, 0, {100, 100}};
}
void run(Plant& plant, const Surfaces& surfaces, double seconds) {
    for (int k = 0; k < int(std::lround(seconds / tickS)); ++k) {
        plant.tick(surfaces);
    }
}
bool sameLine(Plant::Line a, Plant::Line b) {
    return std::ranges::equal(a.points, b.points, [](const TrailPoint& p, const TrailPoint& q) {
        return p.patch == q.patch && p.alongM == q.alongM && p.at == q.at && p.normal == q.normal;
    });
}
bool samePlant(const Plant& a, const Plant& b) {
    bool same = a.size() == b.size();
    for (BranchId id = 0; same && id < a.size(); ++id) {
        const auto x = a.branch(id), y = b.branch(id);
        same = x.key == y.key && x.parent == y.parent && x.done == y.done && x.lengthM == y.lengthM &&
               x.onParentM == y.onParentM && sameLine(a.line(id), b.line(id));
    }
    return same;
}

/// The main stem alone, as a tip and in plants that do not branch or do.
void stem(Count& require) {
    Surfaces surfaces;
    const auto it = surfaces.add(room());
    const SurfaceRef from{it, 0, 0, {1, 1.5}};
    GrowthRules rules;
    rules.seed = 5;
    Growth alone;
    alone.setRules(rules);
    alone.plant(surfaces, from, {1, 0, 0});
    for (int k = 0; k < 300; ++k) {
        alone.tick(surfaces);
    }
    const Plant::Line line{alone.trail().pages(), alone.trail().points()};
    struct Case {
        const char* what;
        Branching branching;
        bool branches;
    };
    for (const auto& c : {Case{"with branching off", {.on = false, .probability = 1}, false},
                          Case{"of no depth", {.on = true, .probability = 1, .depth = 0}, false},
                          Case{"without a chance", {.on = true, .probability = 0}, false},
                          Case{"with room for one tip", {.on = true, .probability = 1, .mostTips = 1}, false},
                          Case{"with branches",
                               {.on = true, .spacingH = .3, .probability = 1, .depth = 3, .mostTips = 40},
                               true}}) {
        Plant plant;
        plant.setRules(rules);
        plant.setBranching(c.branching);
        require(plant.plant(surfaces, from, {1, 0, 0}), "a plant can be planted");
        run(plant, surfaces, 30);
        require(sameLine(plant.line(mainStem), line) &&
                    plant.main().cost().decisions == alone.cost().decisions,
                std::string("the main stem grows the same line ") + c.what);
        require((plant.size() > 5) == c.branches && (c.branches || plant.size() == 1),
                std::string("it has branches or none ") + c.what);
        plant.clear();
        require(plant.size() == 0 && plant.count().born == 0 && plant.points() == 0 && plant.growing() == 0,
                "and nothing is left of it");
    }
}

/// B02: chances at whole multiples of the spacing, at any speed, and the angle.
void spacing(Count& require) {
    Surfaces surfaces;
    const auto it = field(surfaces);
    for (const double hurry : {1., 5., 20.}) {
        for (const double angle : {10., 45., 85.}) {
            Plant plant;
            auto rules = straight();
            rules.rateH *= hurry;
            rules.longestH = 3.1;
            plant.setRules(rules);
            plant.setBranching({.on = true,
                                .spacingH = .5,
                                .probability = 1,
                                .angleDeg = angle,
                                .lengthH = .25,
                                .depth = 1,
                                .mostTips = 16});
            plant.plant(surfaces, middle(it), {1, 0, 0});
            run(plant, surfaces, 14 / hurry + 3);
            require(plant.size() == 7 && plant.count().born == 6 && plant.count().chances == 6 &&
                        near(plant.main().lengthM(), 3.1 * H, 1.1e-5),
                    "a stem of 3.1 with a chance every .5 has six branches");
            bool sides[2]{};
            for (BranchId id = 1; id < plant.size(); ++id) {
                const auto branch = plant.branch(id);
                require(near(branch.onParentM, id * .5 * H, 1e-9), "each at a whole multiple");
                require(near(branch.at.x, 100 + id * .5 * H, 1e-6) && near(branch.at.z, 100, 1e-6),
                        "right on the stem");
                const double turned = std::atan2(branch.towards.z, branch.towards.x) * 180 / std::numbers::pi;
                require(near(std::abs(turned), angle, 1e-6), "at the angle asked for");
                sides[turned > 0] = true;
                const auto points = plant.line(id).points;
                const auto first = points[1].at.wide() - points[0].at.wide();
                require(near(std::atan2(first.z, first.x) * 180 / std::numbers::pi, turned, .02),
                        "and that is how it sets out");
                require(branch.done && branch.cause == Cause::LongEnough &&
                            near(branch.lengthM, .25 * H, 1.1e-5) && branch.lengthM <= .25 * H + 1e-9,
                        "it ends right at its length");
                require(branch.depth == 1 && branch.parent == mainStem, "it is of the first order");
            }
            require(sides[0] && sides[1], "they leave to either side");
        }
    }
}

/// B03: orders, speed, the limit of tips and holding.
void orders(Count& require) {
    Surfaces surfaces;
    const auto it = field(surfaces);
    Plant plant;
    plant.setRules(straight());
    Branching branching{.on = true,
                        .spacingH = .5,
                        .probability = 1,
                        .angleDeg = 60,
                        .lengthH = 2,
                        .speed = .5,
                        .depth = 2,
                        .mostTips = 12};
    plant.setBranching(branching);
    plant.plant(surfaces, middle(it), {1, 0, 0});
    std::vector<double> lengths;
    const auto look = [&](int limit) {
        lengths.assign(plant.size(), 0);
        for (BranchId id = 0; id < plant.size(); ++id) {
            lengths[id] = plant.branch(id).lengthM;
        }
        plant.tick(surfaces);
        int grew = 0;
        bool even = true, short_ = true;
        for (BranchId id = 0; id < plant.size(); ++id) {
            const auto now = plant.branch(id);
            const double more = now.lengthM - (id < lengths.size() ? lengths[id] : 0);
            grew += more > 0;
            const double most = rate * tickS * (id == mainStem ? 1 : .5);
            even &= more <= most + 1e-9 && (more <= 0 || now.done || near(more, most, 1e-9));
            short_ &= id == mainStem || now.lengthM <= 2 * H + 1e-9;
        }
        require(grew <= limit, "no more grow at once than may");
        require(even, "a branch of any order grows half as fast as the stem, and never more in a tick");
        require(short_, "and never longer than it may");
        return grew;
    };
    int most = 0;
    for (int k = 0; k < 250; ++k) {
        most = std::max(most, look(12));
    }
    require(most == 12 && plant.count().tooMany > 0, "as many as may do grow");
    int deepest = 0;
    for (BranchId id = 1; id < plant.size(); ++id) {
        const auto branch = plant.branch(id);
        deepest = std::max(deepest, branch.depth);
        require(branch.depth == plant.branch(branch.parent).depth + 1,
                "a branch is one deeper than its parent");
    }
    require(deepest == 2, "there are branches of the second order and none of a third");
    // Fewer: the oldest go on, the rest stand and owe nothing.
    const auto wasOpen = std::vector<BranchId>(plant.open().begin(), plant.open().end());
    branching.mostTips = 3;
    plant.setBranching(branching);
    const auto standing = plant.branch(wasOpen.back()).lengthM;
    const auto size = plant.size();
    for (int k = 0; k < 20; ++k) {
        require(look(3) == 3, "with room for three the stem and two more grow");
    }
    require(plant.size() == size && plant.branch(wasOpen.back()).lengthM == standing &&
                plant.branch(wasOpen.back()).held && !plant.branch(wasOpen.front()).held,
            "the older ones; no new ones come while others wait");
    require(plant.shownM(wasOpen.back(), 0) == standing, "what stands is drawn standing");
    branching.mostTips = 12;
    plant.setBranching(branching);
    look(12); // checks that nobody jumps
    require(plant.branch(wasOpen.back()).lengthM > standing, "with room again it goes on");
    // Shallower, shorter, off.
    branching.depth = 1;
    plant.setBranching(branching);
    look(12);
    bool ended = true;
    for (BranchId id = 1; id < plant.size(); ++id) {
        ended &= plant.branch(id).depth < 2 || plant.branch(id).done;
    }
    require(ended &&
                std::ranges::all_of(plant.open(), [&](BranchId id) { return plant.branch(id).depth == 1; }),
            "what is deeper than allowed ends where it is");
    const auto points = plant.points();
    branching.on = false;
    plant.setBranching(branching);
    const auto open = plant.open().size();
    const double stemWas = plant.main().lengthM();
    for (int k = 0; k < 50; ++k) {
        require(look(12) == 1, "with branching off only the stem grows");
    }
    require(open > 0 && plant.open().size() == open && plant.points() > points &&
                near(plant.main().lengthM() - stemWas, 5 * rate, 1e-6),
            "the others keep their lines and their tips");
    branching.on = true;
    plant.setBranching(branching);
    const auto before = plant.size();
    look(12);
    require(plant.size() <= before + 1, "on again, the stem makes up for no chance it passed meanwhile");
    branching.lengthH = .25;
    plant.setBranching(branching);
    const auto first = plant.open().front();
    const double was = plant.branch(first).lengthM;
    require(was > .25 * H, "one is longer than");
    look(12);
    require(plant.branch(first).done && plant.branch(first).lengthM == was,
            "what may be now: it ends, whole");
}

/// Another spacing counts from where the tips are.
void anew(Count& require) {
    Surfaces surfaces;
    const auto it = field(surfaces);
    Plant plant;
    plant.setRules(straight());
    Branching branching{.on = true, .spacingH = 1, .probability = 1, .lengthH = .25, .depth = 1};
    plant.setBranching(branching);
    plant.plant(surfaces, middle(it), {1, 0, 0});
    run(plant, surfaces, 10); // 2.5
    require(plant.size() == 3, "two chances in two and a half");
    const double here = plant.main().lengthM();
    branching.spacingH = .2;
    plant.setBranching(branching);
    require(plant.size() == 3 && near(plant.untilChanceM(mainStem), .2 * H, 1e-9),
            "a closer spacing brings nothing after the fact");
    run(plant, surfaces, 1); // .25
    require(plant.size() == 4 && near(plant.branch(3).onParentM, here + .2 * H, 1e-9),
            "the next chance is one spacing on from there");
    branching.probability = 0;
    plant.setBranching(branching);
    run(plant, surfaces, 10);
    require(plant.size() == 4, "and another likelihood holds from the next chance on");
}

/// The same planting, the same plant: at any frame rate, planted again, among other work.
void repeated(Count& require) {
    Surfaces surfaces;
    const auto it = surfaces.add(room());
    const SurfaceRef from{it, 0, 0, {1, 1.5}};
    GrowthRules rules;
    rules.seed = 11;
    rules.rateH = .5;
    const Branching branching{.on = true, .spacingH = .3, .probability = .6, .depth = 3, .mostTips = 24};
    const auto grown = [&](int framesPerSecond) {
        Plant plant;
        plant.setRules(rules);
        plant.setBranching(branching);
        plant.plant(surfaces, from, {1, 0, 0});
        for (int k = 0; k < 40 * framesPerSecond; ++k) {
            plant.update(surfaces, 1. / framesPerSecond);
        }
        return plant;
    };
    auto slow = grown(30);
    const auto quick = grown(120);
    require(slow.count().ticks == 400 && quick.count().ticks == 400, "40 seconds are 400 ticks");
    require(slow.size() > 15 && samePlant(slow, quick), "and the same plant at 30 and 120 frames a second");
    const auto before = allocations();
    slow.plant(surfaces, from, {1, 0, 0});
    require(slow.size() == 1 && slow.count().ticks == 0, "planted again it begins from nothing");
    run(slow, surfaces, 40);
    require(allocations() == before, "and allocates nothing for it");
    require(samePlant(slow, quick), "it grows the same branches again");
    rules.seed = 12;
    slow.setRules(rules);
    slow.plant(surfaces, from, {1, 0, 0});
    run(slow, surfaces, 40);
    require(!samePlant(slow, quick), "another seed, another plant");
    // Likelier: whoever branched before still does.
    std::size_t last = 0;
    for (const double probability : {.1, .4, .7, 1.}) {
        Plant plant;
        auto wide = straight();
        wide.seed = 3;
        plant.setRules(wide);
        plant.setBranching({.on = true,
                            .spacingH = .2,
                            .probability = probability,
                            .lengthH = .25,
                            .depth = 1,
                            .mostTips = 64});
        Surfaces open;
        plant.plant(open, middle(field(open)), {1, 0, 0});
        run(plant, open, 80); // 100 chances
        require(plant.size() >= last && near(double(plant.size() - 1), 100 * probability, 15),
                "about as many chances are taken as asked for");
        last = plant.size();
    }
}

/// Edges to one side or both, a stem that ends, a floor that is taken away.
void places(Count& require) {
    Surfaces surfaces;
    ShapeBuilder b;
    b.plane({{0, 0, 0}, {1, 0, 0}, {0, 0, 1}}, {{{0, 0}, {20, 0}, {20, 1}, {0, 1}}}, {Role::Floor, u"strip"});
    const auto strip = surfaces.add(b.finish());
    Branching branching{
        .on = true, .spacingH = .5, .probability = 1, .angleDeg = 80, .lengthH = .5, .depth = 1};
    Plant plant;
    plant.setRules(straight());
    plant.setBranching(branching);
    plant.plant(surfaces, {strip, 0, 0, {1, .01}}, {1, 0, 0});
    run(plant, surfaces, 12);
    require(plant.size() > 4, "along an edge");
    bool inside = true;
    for (BranchId id = 1; id < plant.size(); ++id) {
        inside &= plant.branch(id).towards.z > 0;
    }
    require(inside, "it only branches to the side that is there");
    Surfaces narrow;
    ShapeBuilder c;
    c.plane({{0, 0, 0}, {1, 0, 0}, {0, 0, 1}}, {{{0, 0}, {20, 0}, {20, .02}, {0, .02}}},
            {Role::Floor, u"ledge"});
    const auto ledge = narrow.add(c.finish());
    plant.plant(narrow, {ledge, 0, 0, {1, .01}}, {1, 0, 0});
    run(plant, narrow, 12);
    require(plant.size() == 1 && plant.count().noWay == plant.count().taken && plant.count().taken > 3 &&
                plant.missed().why == Refusal::NoWay && plant.missed().on == mainStem,
            "with an edge to either side it does not, and says so");
    require(plant.main().state() == GrowthState::Growing, "the stem goes on");
    // The stem gets to its goal; what it put out grows on.
    branching.lengthH = 4;
    branching.angleDeg = 40;
    Surfaces wide;
    const auto it = field(wide);
    plant.setBranching(branching);
    plant.plant(wide, middle(it), {1, 0, 0});
    plant.main().setGoal(wide, {it, 0, 0, {102, 100}});
    run(plant, wide, 6);
    require(plant.main().state() == GrowthState::Reached && plant.growing() == 2, "the stem is there");
    const double was = plant.branch(1).lengthM;
    run(plant, wide, 1);
    require(plant.branch(1).lengthM > was, "and its branches grow on");
    // Pause, one tick, and the floor gone.
    plant.pause();
    const auto ticks = plant.count().ticks;
    plant.update(wide, 5);
    require(plant.paused() && plant.count().ticks == ticks, "paused, no time passes for any of it");
    plant.step(wide);
    require(plant.paused() && plant.count().ticks == ticks + 1, "a step is one tick for all");
    plant.resume();
    const auto points = plant.points();
    wide.remove(it);
    run(plant, wide, 2);
    require(plant.growing() == 0 && plant.points() == points &&
                plant.branch(1).state == GrowthState::Suspended,
            "without a floor all wait, and nothing is forgotten");
}

/// Branches keep from their own line and from each other.
void apart(Count& require) {
    Surfaces surfaces;
    const auto it = field(surfaces);
    GrowthRules rules;
    rules.wideTurnDeg = 40;
    Plant plant;
    plant.setRules(rules);
    plant.setBranching({.on = true,
                        .spacingH = .3,
                        .probability = 1,
                        .angleDeg = 30,
                        .lengthH = 4,
                        .depth = 1,
                        .mostTips = 30});
    plant.plant(surfaces, middle(it), {1, 0, 0});
    run(plant, surfaces, 40);
    // How much of all lines lies on top of another, a good way from where they part.
    std::size_t close = 0, all = 0;
    for (BranchId a = 1; a < plant.size(); ++a) {
        const auto home = plant.branch(a).at;
        for (const auto& p : plant.line(a).points) {
            if (length(p.at.wide() - home) < .3 * H) {
                continue;
            }
            ++all;
            bool on = false;
            for (BranchId other = 0; other < plant.size() && !on; ++other) {
                on = other != a && std::ranges::any_of(plant.line(other).points, [&](const TrailPoint& q) {
                         return length(q.at.wide() - p.at.wide()) < .015 * H;
                     });
            }
            close += on;
        }
    }
    require(all > 300 && close < all / 20, "their lines cross but do not run on each other");
}

/// More than there is room for: nothing old is given up.
void full(Count& require) {
    Surfaces surfaces;
    const auto it = field(surfaces);
    Plant plant;
    auto rules = straight();
    rules.rateH = 5;
    plant.setRules(rules);
    plant.setBranching({.on = true,
                        .spacingH = .1,
                        .probability = 1,
                        .lengthH = .25,
                        .speed = 1.5,
                        .depth = 1,
                        .mostTips = 64});
    plant.plant(surfaces, {it, 0, 0, {2, 100}}, {1, 0, 0});
    run(plant, surfaces, 20);
    const auto early = plant.line(1).points.back().at;
    plant.main().turn(surfaces, {-1, 0, .1});
    run(plant, surfaces, 40);
    require(plant.size() == Plant::mostBranches && plant.count().noRoom > 0 &&
                plant.missed().why == Refusal::NoRoom,
            "at some length there is no room for more");
    require(plant.line(1).points.back().at == early && plant.main().state() == GrowthState::Growing,
            "the first branch is still there and the stem grows on");
}
} // namespace

int main() {
    Count require;
    stem(require);
    spacing(require);
    orders(require);
    anew(require);
    repeated(require);
    places(require);
    apart(require);
    full(require);
    std::printf("%d checks, %d failed\n", require.checks, require.failed);
    return require.failed ? 1 : 0;
}
