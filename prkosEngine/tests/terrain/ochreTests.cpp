// The openings of the OchreV1 look: the opening ratio and see-through share over the seeds 0..19, the
// openings of a preview against those of the full build, the density and see-through controls, and that
// nothing but the openings' look changes.
#include "prkos/procgen/terrain/build.hpp"
#include "prkos/procgen/terrain/description.hpp"
#include "prkos/procgen/terrain/layout.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <set>
#include <string>
#include <tuple>
#include <utility>

using namespace prkos::terrain;

namespace {
int failures = 0;
void check(bool ok, const std::string& what) {
    if (!ok) {
        std::fprintf(stderr, "FAIL %s\n", what.c_str());
        failures++;
    }
}
layout::Layout layoutOf(std::uint32_t seed) {
    layout::Params p;
    p.seed = seed;
    p.width = 2400;
    p.height = 1440;
    p.ground = 1320;
    const std::vector<layout::Curve> curves{
        {{96, 720}, {480, 720}}, {{696, 240}, {2256, 240}}, {{720, 840}, {2184, 840}}};
    return layout::generate(curves, p);
}

const std::vector<Hole>& holesOf(const Description& d) {
    return d.parts.body.holes;
}
double areaOf(const Description& d) {
    double A = 0;
    for (const Hole& h : holesOf(d)) {
        A += std::abs(core::ringArea(h.ring));
    }
    return A;
}
Description built(const layout::Layout& L, double density, double through, BuildOptions o = {}) {
    o.visual = VisualParamsV2{};
    o.visual.holeDensity = density;
    o.visual.throughRatio = through;
    return build(L, o);
}

/// The openings of a preview (previewOptions: a three times coarser grid) against those of the full build.
struct PreviewCount {
    int openings = 0; ///< In the previews.
    int found = 0;    ///< Of them, in a cell that holds an opening in the full build too.
};

/// A preview shows the openings of the full build: where both have the same opening (cell and ring) it is of
/// the same class, and an opening of the preview grew in a cell that holds one in the full build too. The
/// coarser grid loses small openings, so the full build has more; and where the coarse outline of the body
/// itself is thicker than the full one (a narrow gap it does not resolve), it may hold an opening the full
/// build does not have - rarely, see harness().
void previewAgrees(std::uint32_t seed, const layout::Layout& L, const Description& full,
                   PreviewCount& count) {
    const Description preview = built(L, 0.45, 0.20, previewOptions());
    std::set<std::pair<int, int>> cells;
    std::map<std::tuple<int, int, std::uint32_t>, CavityKind> classes;
    for (const Hole& h : holesOf(full)) {
        cells.insert({h.cavity->cellI, h.cavity->cellJ});
        classes[{h.cavity->cellI, h.cavity->cellJ, h.cavity->ring}] = h.cavity->kind;
    }
    for (const Hole& h : holesOf(preview)) {
        const Cavity& c = *h.cavity;
        const auto same = classes.find({c.cellI, c.cellJ, c.ring});
        check(same == classes.end() || same->second == c.kind,
              "seed " + std::to_string(seed) + ", cell (" + std::to_string(c.cellI) + ", " +
                  std::to_string(c.cellJ) + ") ring " + std::to_string(c.ring) +
                  ": an opening is of the same class in the preview and in the full build");
        count.openings++;
        count.found += cells.contains({c.cellI, c.cellJ}) ? 1 : 0;
    }
}

void harness() {
    double legacyArea = 0, area = 0;
    int openings = 0, through = 0;
    PreviewCount previewed;
    for (std::uint32_t s = 0; s < 20; s++) {
        const layout::Layout L = layoutOf(s);
        const Description a = build(L), b = built(L, 0.45, 0.20);
        legacyArea += areaOf(a);
        area += areaOf(b);
        check(a.collision.rings == b.collision.rings && a.walkable.lines == b.walkable.lines,
              "seed " + std::to_string(s) + ": collision and walk lines are the same in both looks");
        for (const Hole& h : holesOf(b)) {
            check(h.cavity.has_value() && (h.cavity->kind == CavityKind::Through) == h.through,
                  "every opening has its cavity and it agrees with through");
            openings++;
            through += h.through ? 1 : 0;
        }
        previewAgrees(s, L, b, previewed);
    }
    // Measured: 1077 of the previews' 1082 openings are in the full build (where the other 5 lie, the coarse
    // grid sees the body thicker or the opening larger than the full one does), and they are 89 per cent of
    // the full builds' 1213.
    const std::string shown = std::to_string(previewed.found) + " of " + std::to_string(previewed.openings);
    check(previewed.found * 100 >= previewed.openings * 99,
          "the previews' openings are the full build's: " + shown);
    check(previewed.found * 100 >= openings * 85, "the previews show most of the openings: " + shown +
                                                      ", the full builds " + std::to_string(openings));
    check(openings >= 1000, "enough openings: " + std::to_string(openings));
    const double share = 100.0 * through / openings;
    check(std::abs(share - 20) < 4, "see-through share " + std::to_string(share) + " per cent");
    const double ratio = area / legacyArea;
    check(std::abs(ratio - 0.60) < 0.05, "opening area against Legacy: " + std::to_string(ratio));
}

void controls() {
    const layout::Layout L = layoutOf(5);
    check(built(L, 0, 0.2).parts.body.holes.empty(), "density 0 leaves no opening");
    check(toJson(built(L, 0.45, 0.2)) == toJson(built(L, 0.45, 0.2)),
          "the same input gives the same terrain");
    const Description none = built(L, 0.45, 0), all = built(L, 0.45, 1);
    check(std::ranges::none_of(holesOf(none), [](const Hole& h) { return h.through; }), "ratio 0: all blind");
    check(std::ranges::all_of(holesOf(all), [](const Hole& h) { return h.through; }),
          "ratio 1: all see-through");
    check(holesOf(none).size() == holesOf(all).size(), "the see-through ratio does not change the rings");
    std::size_t last = 0;
    for (int i = 0; i <= 10; i++) {
        const Description d = built(L, 0.45, i / 10.0);
        const std::size_t n = static_cast<std::size_t>(
            std::ranges::count_if(holesOf(d), [](const Hole& h) { return h.through; }));
        check(n >= last, "the see-through count never falls as the ratio rises");
        check(holesOf(d).size() == holesOf(none).size(), "same ring count at ratio " + std::to_string(i));
        last = n;
    }
    // the candidates of a lower density stay when it rises
    std::set<std::pair<int, int>> few;
    const Description fewD = built(L, 0.3, 0.2), manyD = built(L, 0.6, 0.2);
    for (const Hole& h : holesOf(fewD)) {
        few.insert({h.cavity->cellI, h.cavity->cellJ});
    }
    std::set<std::pair<int, int>> many;
    for (const Hole& h : holesOf(manyD)) {
        many.insert({h.cavity->cellI, h.cavity->cellJ});
    }
    std::size_t kept = 0;
    for (const auto& c : few) {
        kept += many.count(c);
    }
    check(kept * 10 >= few.size() * 9,
          "the cells of a lower density stay: " + std::to_string(kept) + " of " + std::to_string(few.size()));
}
} // namespace

int main() {
    harness();
    controls();
    if (failures > 0) {
        std::fprintf(stderr, "%d checks failed\n", failures);
        return 1;
    }
    std::puts("terrain ochre openings: ok");
    return 0;
}
