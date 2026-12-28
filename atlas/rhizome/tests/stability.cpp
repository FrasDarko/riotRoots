// STAB and PERF: the same again, planting and building anew, and what a tick costs.
#include "atlas/rhizome/experiment.hpp"
#include "atlas/rhizome/tests/common.hpp"
#include <chrono>

namespace atlas::rhizome {
namespace {
bool same(const rz::Growth& a, const rz::Growth& b, std::size_t count) {
    const auto p = a.trail().points(), q = b.trail().points();
    return p.size() >= count && q.size() >= count &&
           std::equal(p.begin(), p.begin() + std::ptrdiff_t(count), q.begin(),
                      [](const rz::TrailPoint& x, const rz::TrailPoint& y) {
                          return x.at == y.at && x.normal == y.normal && x.alongM == y.alongM &&
                                 x.patch == y.patch;
                      });
}
bool same(const rz::Growth& a, const rz::Growth& b) {
    return a.trail().points().size() == b.trail().points().size() && same(a, b, a.trail().points().size()) &&
           a.state() == b.state() && a.cost().decisions == b.cost().decisions &&
           a.cost().passages == b.cost().passages;
}

void again(Probe& t) {
    auto& scene = t.scene("S1");
    const auto& from = t.anchor(scene, "P0");
    const bool frames = t.variant() == "frame rates";
    const auto rules = t.preset(frames ? "P01" : t.variant());
    rz::Growth first;
    first.setRules(rules);
    plant(t, first, scene, from, from.towards);
    t.grow(first, scene, {.heights = 8, .ticks = 400, .settle = false});
    t.keep(first, scene, "first");
    t.metric("grown", first.lengthM() / H, "H");
    if (frames) {
        // The same seconds in frames of any length: the same ticks and the same line.
        for (const int rate : {30, 60, 120, 144}) {
            rz::Growth growth;
            growth.setRules(rules);
            growth.plant(scene.surfaces, from.at, from.towards);
            for (int frame = 0; growth.cost().ticks < first.cost().ticks && frame < 100 * rate; ++frame) {
                growth.update(scene.surfaces, 1. / rate);
                if (frame % 64 == 0) {
                    t.breathe();
                }
            }
            t.is("the same line at " + std::to_string(rate) + " frames per second", same(first, growth));
        }
        return;
    }
    // In a world of its own, made anew.
    auto& other = t.scene("S1");
    rz::Growth second;
    second.setRules(rules);
    plant(t, second, other, t.anchor(other, "P0"), from.towards);
    t.grow(second, other, {.heights = 8, .ticks = 400, .settle = false});
    t.is("the same seed grows the same line, bit for bit", same(first, second));
    auto changed = rules;
    ++changed.seed;
    rz::Growth third;
    third.setRules(changed);
    third.plant(scene.surfaces, from.at, from.towards);
    Probe::run(third, scene, 8, 400);
    t.keep(third, scene, "next seed");
    t.is("another seed grows another line", !same(first, third));
}

void anew(Probe& t) {
    auto& scene = t.scene("S1");
    if (t.variant() == "reset") {
        const auto& from = t.anchor(scene, "P0");
        const auto rules = t.preset("P01");
        rz::Growth first, growth;
        first.setRules(rules);
        plant(t, first, scene, from, from.towards);
        Probe::run(first, scene, 3, 200);
        growth.setRules(rules);
        const auto things = scene.surfaces.instances().size();
        const auto revision = scene.surfaces.revision();
        const auto capacity = growth.trail().capacity();
        for (int k = 0; k < 100; ++k) {
            t.breathe();
            growth.plant(scene.surfaces, from.at, from.towards);
            Probe::run(growth, scene, 3, 200);
            t.is("every reset grows the same line", same(first, growth));
        }
        t.keep(growth, scene, "after a hundred resets");
        t.is("the world is left as it was",
             scene.surfaces.instances().size() == things && scene.surfaces.revision() == revision);
        t.is("and its memory", growth.trail().capacity() == capacity);
        return;
    }
    // The room of the greenhouse, cast anew while a tip grows on its rib.
    const auto put = [&](std::uint32_t seed) {
        auto made = t.library().recast(seed);
        return scene.add(std::move(made.shape), {{200, 0, 0}, 0});
    };
    constexpr std::uint32_t seed = 3;
    const auto old = put(seed);
    Scene alone; // only to find its places by name
    alone.add({std::string(Library::mainRoom), scene.surfaces.shared(old)});
    findAnchors(alone, Library::mainRoom);
    const auto* place = alone.anchor("P8");
    if (!place) {
        throw CannotRun("the window has no long rib");
    }
    auto from = *place;
    from.at.instance = old;
    auto rules = t.plain();
    rules.structure = rules.axis = 1;
    rz::Growth growth, whole;
    growth.setRules(rules);
    whole.setRules(rules);
    plant(t, growth, scene, from, from.towards);
    plant(t, whole, scene, from, from.towards);
    t.grow(whole, scene, {.heights = 1.2, .settle = false});
    t.grow(growth, scene, {.heights = .6, .settle = false});
    const double grown = growth.lengthM();
    const auto planned = evaluate(scene.surfaces, whole.tip()).at;
    const auto next = put(t.variant() == "same shape" ? seed : seed + 1);
    const bool went = growth.rehome(scene.surfaces, old, next);
    scene.surfaces.remove(old);
    if (t.variant() == "same shape") {
        t.is("it goes over to the building that took its place", went && growth.tip().instance == next);
        t.grow(growth, scene, {.heights = 1.2, .settle = false});
        t.keep(growth, scene, "over the regeneration");
        // It chooses its way anew there, a little earlier than it would have, and so not quite the same.
        t.near("and grows on as long", growth.lengthM(), whole.lengthM(), .03 * H, "m");
        t.atMost("next to where it would have been",
                 math::length(evaluate(scene.surfaces, growth.tip()).at - planned), .05, "m");
        return;
    }
    t.is("a different window does not take it over", !went);
    growth.tick(scene.surfaces);
    t.is("it waits and says why",
         growth.state() == GrowthState::Suspended && growth.cause() != rz::Cause::None);
    t.near("and does not grow meanwhile", growth.lengthM(), grown, 0, "m");
    t.event("it says: " + std::string(nameOf(growth.cause())));
    // Planted again on the new one it is as good as new.
    Scene fresh;
    fresh.add({std::string(Library::mainRoom), scene.surfaces.shared(next)});
    findAnchors(fresh, Library::mainRoom);
    if (const auto* there = fresh.anchor("P8")) {
        auto at = *there;
        at.at.instance = next;
        plant(t, growth, scene, at, at.towards);
        t.grow(growth, scene, {.heights = .6});
        t.keep(growth, scene, "planted again");
        t.atLeast("planted again it grows", growth.lengthM(), .6 * H - .05, "m");
    }
}

/// Every line is grown three times and each tick counts with its quickest time: the ticks are the same to the
/// bit, so what differs is what the rest of the computer took. The first time stands beside it as it came.
void cost(Probe& t) {
    auto& scene = t.scene("S1");
    const auto &from = t.anchor(scene, "P0"), &to = t.anchor(scene, "P7");
    const bool aimed = t.variant() == "to a goal";
    auto rules = t.preset("P01");
    std::vector<double> times, asTheyCame, line;
    rz::Growth growth;
    rz::GrowthCost sum;
    double search = 0;
    const auto now = [] { return std::chrono::steady_clock::now(); };
    const auto us = [](auto span) { return std::chrono::duration<double, std::micro>(span).count(); };
    for (int run = 0; run < 24; ++run) {
        rules.seed = t.seed() + std::uint64_t(run);
        growth.setRules(rules);
        line.clear();
        double quickest = 1e30;
        for (int time = 0; time < 3; ++time) {
            t.breathe();
            plant(t, growth, scene, from, from.towards);
            if (aimed) {
                const auto began = now();
                growth.setGoal(scene.surfaces, to.at);
                quickest = std::min(quickest, us(now() - began));
            }
            const auto was = growth.cost();
            for (std::size_t k = 0;
                 k < 600 && growth.state() == GrowthState::Growing && growth.lengthM() < 14 * H; ++k) {
                const auto began = now();
                growth.tick(scene.surfaces);
                const double spent = us(now() - began);
                if (time == 0) {
                    line.push_back(spent);
                } else {
                    line[k] = std::min(line[k], spent);
                }
                if (time == 0 && run > 1) { // the first two only warm the caches
                    asTheyCame.push_back(spent);
                }
            }
            const auto& is = growth.cost();
            sum.ticks += is.ticks - was.ticks;
            sum.moves += is.moves - was.moves;
            sum.tried += is.tried - was.tried;
            sum.ranked += is.ranked - was.ranked;
            sum.pieces += is.pieces - was.pieces;
        }
        if (run > 1) {
            times.insert(times.end(), line.begin(), line.end());
        }
        if (aimed) {
            search = std::max(search, quickest);
        }
    }
    t.keep(growth, scene, "the last of them");
    if (!t.atLeast("ticks measured", double(times.size()), 1000, "")) {
        return;
    }
    std::ranges::sort(times);
    std::ranges::sort(asTheyCame);
    const auto at = [&](double share) { return times[std::size_t(share * double(times.size() - 1))]; };
    t.metric("p95 of a tick", at(.95), "us");
    t.metric("median", at(.5), "us");
    t.metric("p99", at(.99), "us");
    t.metric("longest", times.back(), "us");
    t.metric("p95 beside what else ran", asTheyCame[std::size_t(.95 * double(asTheyCame.size() - 1))], "us");
    if (aimed) {
        t.metric("search for a goal, longest", search, "us");
    }
    const double ticks = double(std::max<std::uint64_t>(sum.ticks, 1));
    t.metric("moves by tick", double(sum.moves) / ticks, "");
    t.metric("directions ranked by tick", double(sum.ranked) / ticks, "");
    t.metric("directions tried by tick", double(sum.tried) / ticks, "");
    t.metric("pieces of surface by tick", double(sum.pieces) / ticks, "");
    t.metric("shapes of the level", double(scene.bytes()) / 1048576, "MB");
    t.metric("a line of full length", double(growth.trail().capacity() * sizeof(rz::TrailPoint)) / 1024,
             "KB");
    t.atMost("p95 of a tick", at(.95), 100, "us");
}
} // namespace

void addStability(std::vector<TestSpec>& all) {
    all.push_back({.id = "STAB-01",
                   .group = "STAB",
                   .title = "The same seed, the same line",
                   .expects = "Bit for bit, in a world made anew and at any frame rate",
                   .scene = "S1",
                   .covers = "T13",
                   .main = true,
                   .variants = {"P01", "P02", "P03", "P04", "P05", "frame rates"},
                   .run = again});
    all.push_back(
        {.id = "STAB-02",
         .group = "STAB",
         .title = "Planted anew, built anew",
         .expects = "The same line after every reset; over to a building that is the same, else a halt",
         .scene = "S1",
         .covers = "T12 T15",
         .main = true,
         .variants = {"reset", "same shape", "other shape"},
         .run = anew});
    all.push_back({.id = "PERF-03",
                   .group = "PERF",
                   .title = "What a tick costs the CPU",
                   .expects = "95 of 100 ticks within a tenth of a millisecond",
                   .scene = "S1",
                   .main = true,
                   .variants = {"free", "to a goal"},
                   .run = cost});
}
} // namespace atlas::rhizome
