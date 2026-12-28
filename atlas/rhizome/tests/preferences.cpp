// PREF: what a plant prefers: more of it where one sees it and less over itself, no surface closed by that,
// and the same plant whoever looks on.
#include "atlas/rhizome/experiment.hpp"
#include "atlas/rhizome/tests/common.hpp"
#include <chrono>

namespace atlas::rhizome {
namespace {
using rz::Exposure;
using rz::mainStem;
using rz::Plant;
using rz::Preferences;

struct Trial {
    const char* label;
    Preferences preferences;
};
constexpr std::array trials{Trial{"A 0/0", {0, 0}}, Trial{"B 80/0", {.8, 0}}, Trial{"C 0/60", {0, .6}},
                            Trial{"D 80/60", {.8, .6}}};

bool same(const Plant& a, const Plant& b) {
    bool all = a.size() == b.size();
    for (rz::BranchId id = 0; all && id < a.size(); ++id) {
        const auto p = a.line(id), q = b.line(id);
        all = std::ranges::equal(p.points, q.points, [](const rz::TrailPoint& x, const rz::TrailPoint& y) {
            return x.patch == y.patch && x.alongM == y.alongM && x.at == y.at && x.normal == y.normal;
        });
    }
    return all;
}
/// Until all branches together are so long. @return How long they are.
double growTo(Probe& t, Plant& plant, const Scene& scene, double lengthM) {
    double grown = 0;
    for (int k = 0; grown < lengthM && plant.growing() > 0; ++k) {
        plant.tick(scene.surfaces);
        grown = lengthOf(plant);
        if (k % 32 == 0) {
            t.breathe();
        }
    }
    return grown;
}

/// V1: plants of one length from one place. 20 H as in the first look at it; 200 H as when it has filled the
/// room, over four seeds, since one of them says little about so many branches.
void compared(Probe& t) {
    auto& scene = t.scene("S1");
    const auto& from = t.anchor(scene, "P0");
    auto rules = t.preset("P01");
    const bool brief = t.variant() == "20 H";
    const double wantedM = (brief ? 20 : 200) * H;
    const auto grown = [&](const Preferences* preferences, double lengthM) {
        Plant plant;
        plant.setView(rz::View::of({.rise = scene.rise}));
        plant.setRules(rules);
        plant.setBranching({.on = true});
        if (preferences) {
            plant.setPreferences(*preferences);
        }
        rhizome::plant(t, plant, scene, from, from.towards);
        growTo(t, plant, scene, lengthM);
        return plant;
    };
    std::array<Cover, trials.size()> sums;
    const int seeds = brief ? 1 : 4;
    for (int seed = 0; seed < seeds; ++seed) {
        rules.seed = t.seed() + std::uint64_t(seed);
        double commonM = wantedM;
        std::vector<Plant> plants;
        for (const auto& trial : trials) {
            plants.push_back(grown(&trial.preferences, wantedM));
            commonM = std::min(commonM, lengthOf(plants.back()));
        }
        if (commonM < wantedM) {
            t.event("one of them ended sooner: all are compared at " + std::to_string(commonM / H) + " H");
            for (std::size_t k = 0; k < trials.size(); ++k) {
                plants[k] = grown(&trials[k].preferences, commonM);
            }
        }
        for (std::size_t k = 0; k < trials.size(); ++k) {
            const auto cover = coverOf(plants[k], scene.surfaces);
            t.is("every cell was counted", !cover.overflowed);
            t.near("compared at one length", cover.lengthM / commonM, 1, .03, "");
            sums[k].lengthM += cover.lengthM;
            sums[k].repeatedM += cover.repeatedM;
            for (std::size_t what = 0; what < cover.onM.size(); ++what) {
                sums[k].onM[what] += cover.onM[what];
            }
            if (seed == 0) {
                const std::string label = trials[k].label;
                t.keep(plants[k], scene, label);
                t.event(label + ": " + std::string(nameOf(plants[k].main().state())) + ", " +
                        std::to_string(lengthOf(plants[k]) / H) + " H in all, " +
                        std::to_string(plants[k].size() - 1) + " side branches");
            }
        }
        t.is("0/0 is the plant that knows of no preference", same(plants[0], grown(nullptr, commonM)));
    }
    for (std::size_t k = 0; k < trials.size(); ++k) {
        const std::string label = trials[k].label;
        const auto& sum = sums[k];
        t.metric(label + ": on the rear wall", 100 * sum.share(Exposure::RearWall), "%");
        t.metric(label + ": on window frames", 100 * sum.share(Exposure::Frame), "%");
        t.metric(label + ": on ribs", 100 * sum.share(Exposure::Rib), "%");
        t.metric(label + ": on hidden surfaces", 100 * sum.share(Exposure::Hidden), "%");
        t.metric(label + ": over itself", 100 * sum.again(), "%");
        t.metric(label + ": length", sum.lengthM / H / seeds, "H");
    }
    const auto shown = [&](std::size_t k) { return 100 * sums[k].share(Exposure::RearWall); };
    t.atLeast("B: more of it on the rear wall than A", shown(1) - shown(0), 10, "%");
    t.atLeast("D: more of it on the rear wall than A", shown(3) - shown(0), 10, "%");
    if (!brief) { // so little hardly comes back to where it was
        t.atMost("C: over itself, by A", sums[2].again() / sums[0].again(), .95, "");
        t.atMost("D: over itself, by B", sums[3].again() / sums[1].again(), 1, "");
    }
    t.atMost("D: on hidden surfaces, by A", sums[3].share(Exposure::Hidden) / sums[0].share(Exposure::Hidden),
             .6, "");
}

/// V2: with both in full, goals on what shows badly, a rib to wind round, and a goal that is never near
/// enough.
void reached(Probe& t) {
    auto& scene = t.scene("S1");
    const auto kind = t.variant();
    auto rules = t.preset(kind == "winding round a rib" ? "P05" : "P01");
    Plant plant;
    plant.setView(rz::View::of({.rise = scene.rise}));
    plant.setPreferences({1, 1});
    if (kind == "winding round a rib") {
        rules.wrap = 1;
        rules.axis = 0;
        rules.organic = 0;
        rules.spiralH = .45;
        const auto& from = t.anchor(scene, "P8");
        double along[2]{};
        for (const int on : {0, 1}) {
            plant.setRules(rules);
            plant.setPreferences({double(on), double(on)});
            rhizome::plant(t, plant, scene, from, from.towards);
            const auto start = evaluate(scene.surfaces, from.at).at;
            growTo(t, plant, scene, 5 * H);
            const auto line = plant.line(mainStem);
            t.keep(line, scene, on ? "in full" : "without");
            along[on] = math::length(line.points.back().at.wide() - start);
            const auto cover = coverOf(plant, scene.surfaces);
            t.metric(on ? "over itself" : "without: over itself", 100 * cover.again(), "%");
            t.atMost("a screw is no crowd: over itself", 100 * cover.again(), 5, "%");
        }
        t.metric("along the rib", along[1] / H, "H");
        t.metric("without", along[0] / H, "H");
        t.atLeast("it gets on along the rib as without them", along[1] / along[0], .85, "");
        return;
    }
    const bool never = kind == "a goal out of reach";
    if (never) {
        rules.goalH = -1;
    }
    plant.setRules(rules);
    auto from = t.anchor(scene, "P0");
    rz::SurfaceRef to = t.anchor(scene, "P7").at;
    if (kind == "over the roof") {
        const auto place = scene.near({54.66, -15.1, 2.4}, 1, Library::mainRoom);
        if (!place) {
            throw CannotRun("the room has no roof there");
        }
        to = *place;
    } else if (kind == "under a platform") {
        const auto ledge = ledgeOf(scene);
        from = {ledge.above, {1, 0, 0}, "the wall over a platform"};
        to = ledge.under;
    }
    plant.main().setGoal(scene.surfaces, to);
    rhizome::plant(t, plant, scene, from, from.towards);
    const double wayM = plant.main().route().from(scene.surfaces, from.at).distanceM;
    for (int k = 0; k < 3000 && plant.main().state() == GrowthState::Growing; ++k) {
        plant.tick(scene.surfaces);
        if (k % 32 == 0) {
            t.breathe();
        }
    }
    t.keep(plant.line(mainStem), scene, "main stem");
    const auto cover = coverOf(plant, scene.surfaces);
    t.metric("grown", cover.lengthM / H, "H");
    t.metric("the way", wayM / H, "H");
    t.event("it ends " + std::string(nameOf(plant.main().state())) + ": " +
            std::string(nameOf(plant.main().cause())));
    if (never) {
        t.is("a loop without headway is put to sleep", plant.main().state() == GrowthState::Dormant);
        t.atMost("grown, by the way there", cover.lengthM / wayM, 6, "");
        return;
    }
    const double badlyM =
        cover.onM[std::size_t(Exposure::Roof)] + cover.onM[std::size_t(Exposure::Underside)];
    t.metric("on roof and undersides", badlyM / H, "H");
    t.is("it is reached", plant.main().state() == GrowthState::Reached);
    t.atLeast("over what shows badly", badlyM / H, .3, "H");
    t.atMost("grown, by the way there", cover.lengthM / wayM, 1.35, "");
}

/// V3: nobody who looks on changes it, and what a tick costs with them and without.
void lookedAt(Probe& t) {
    auto& scene = t.scene("S1");
    const auto& from = t.anchor(scene, "P0");
    const auto rules = t.preset("P01");
    if (t.variant() == "the same again") {
        const auto recipe = [&](const char* name) {
            return loadRecipe(t.library().assets() / "rhizome" / "recipes" / name).preferences;
        };
        t.is("a recipe from before has none", recipe("greenhouse-branching.json") == Preferences{});
        t.is("and one that names them has those",
             recipe("greenhouse-visible-walls.json") == Experiment::usual);
        const std::shared_ptr<Scene> here(&scene, [](Scene*) {});
        std::vector<std::unique_ptr<Experiment>> runs;
        for (const int frames : {60, 60, 144}) {
            const bool looks = runs.size() == 1;
            auto& run = *runs.emplace_back(std::make_unique<Experiment>(here));
            run.setRules(rules);
            run.setBranching({.on = true});
            run.setPreferences(Experiment::usual);
            t.is("it can be planted there", run.plant(from.at, from.towards));
            for (int frame = 0; frame < 60 * frames; ++frame) {
                // As the overlay asks for the cells and leaves them again, and the panel measures.
                if (looks && frame % 40 == 0) {
                    run.showCells(frame % 80 == 0);
                    static_cast<void>(coverOf(run.plant(), scene.surfaces));
                }
                run.advance(1. / frames);
            }
            t.breathe();
        }
        const auto& first = runs[0]->plant();
        t.keep(first, scene, "D 80/60");
        t.metric("grown", lengthOf(first) / H, "H");
        t.metric("side branches", double(first.size() - 1), "");
        t.is("the same plant with its cells shown", same(first, runs[1]->plant()));
        t.is("and at another frame rate", same(first, runs[2]->plant()));
        // A hundred times as fast: what is behind its clock then is work left over and no other way.
        for (const bool prefers : {false, true}) {
            auto& run = *runs.emplace_back(std::make_unique<Experiment>(here));
            run.setRules(rules);
            run.setBranching({.on = true});
            run.setPreferences(prefers ? Experiment::usual : Preferences{});
            run.plant(from.at, from.towards);
            run.speed = 100;
            double late = 0;
            for (int frame = 0; frame < 36; ++frame) {
                run.advance(1. / 60);
                late = std::max(late, run.lateS());
            }
            t.metric(prefers ? "D at 100x: most behind its clock" : "A at 100x: most behind its clock", late,
                     "s");
            t.metric(prefers ? "D: owed by the stem" : "A: owed by the stem", run.growth().owedM(), "m");
            t.is("a hundred times as fast it keeps up", late == 0);
        }
        t.is("and at a hundred times the speed", same(first, runs.back()->plant()));
        const auto passages = [](const Plant& plant) {
            std::vector<std::uint32_t> out;
            for (const auto& passage : plant.main().passages()) {
                out.push_back(passage.to);
            }
            return out;
        };
        t.is("over the same borders", passages(first) == passages(runs[1]->plant()));
        return;
    }
    // As B05: the ticks are the same every time, so the quickest of three is what they cost.
    std::array<double, 2> middle{}, late{};
    for (const int on : {0, 1}) {
        Plant plant;
        plant.setView(rz::View::of({.rise = scene.rise}));
        std::vector<double> times;
        double active = 0;
        std::size_t ticks = 0;
        for (int seed = 0; seed < 6; ++seed) {
            auto own = rules;
            own.seed = t.seed() + std::uint64_t(seed);
            plant.setRules(own);
            // Chances enough for as many tips as may be: then both have as many.
            plant.setBranching(
                {.on = true, .spacingH = .2, .probability = 1, .lengthH = 6, .speed = 1, .depth = 3});
            plant.setPreferences(on ? Experiment::usual : Preferences{});
            std::vector<double> line(300, 1e30);
            for (int time = 0; time < 3; ++time) {
                t.breathe();
                rhizome::plant(t, plant, scene, from, from.towards);
                for (auto& spent : line) {
                    const auto began = std::chrono::steady_clock::now();
                    plant.tick(scene.surfaces);
                    spent = std::min(spent, std::chrono::duration<double, std::micro>(
                                                std::chrono::steady_clock::now() - began)
                                                .count());
                    active += plant.growing();
                    ++ticks;
                }
            }
            if (seed > 0) { // the first warms the caches
                times.insert(times.end(), line.begin(), line.end());
            }
        }
        std::ranges::sort(times);
        const std::string label = on ? "D 80/60" : "A 0/0";
        const auto at = [&](double share) { return times[std::size_t(share * double(times.size() - 1))]; };
        middle[std::size_t(on)] = at(.5);
        late[std::size_t(on)] = at(.95);
        t.metric(label + ": median of a tick", at(.5), "us");
        t.metric(label + ": p95 of a tick", at(.95), "us");
        t.metric(label + ": tips that grew", active / double(ticks), "");
        const auto& cells = plant.habitat().cells;
        if (on) {
            t.metric("cells in use", double(cells.used()), "");
            t.metric("memory of all cells", double(cells.bytes()) / 1024, "KB");
            t.metric("memory of what shows", double(plant.habitat().appeal.bytes()) / 1024, "KB");
        } else {
            t.is("without them no cells are held", cells.bytes() == 0 && !plant.counting());
        }
    }
    t.metric("median, D by A", middle[1] / middle[0], "");
    t.atMost("p95 of a tick with them", late[1], 100. * rz::Branching{}.mostTips, "us");
}
} // namespace

void addPreferences(std::vector<TestSpec>& all) {
    all.push_back({.id = "V1",
                   .group = "PREF",
                   .title = "More where one sees it, less over itself",
                   .expects =
                       "Four plants of one length: with wall affinity more lies on the rear wall, with "
                       "saturation less over itself; 0/0 is the plant without preferences",
                   .scene = "S1",
                   .preset = "P01",
                   .variants = {"20 H", "200 H"},
                   .run = compared});
    all.push_back(
        {.id = "V2",
         .group = "PREF",
         .title = "Nothing is closed by it",
         .expects = "With both at 100 %: goals on a roof and under a platform are reached, a screw gets "
                    "on, a loop without headway ends",
         .scene = "S1",
         .variants = {"over the roof", "under a platform", "winding round a rib", "a goal out of reach"},
         .run = reached});
    all.push_back(
        {.id = "V3",
         .group = "PREF",
         .title = "The same again, and its cost",
         .expects = "The same line with its cells shown or not, at any frame rate; what it adds to a tick",
         .scene = "S1",
         .preset = "P01",
         .variants = {"the same again", "cost"},
         .run = lookedAt});
}
} // namespace atlas::rhizome
