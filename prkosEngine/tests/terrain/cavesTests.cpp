// Checks the caves of the terrain generator (layout.hpp): a drop between two floors under one level
// opens a shaft from the upper passage down into the lower one (the gallery cap of SCALE is measured from
// the highest floor nearby), and a floor curve may give its gallery a passage, a ceiling and a back wall
// of its own (CurveParams clearance, hang, backOpen) without changing another gallery. A floor curve that
// sets `dark` makes its gallery a closed cave (Parts::caves) and changes no rock: the scene puts the rock
// behind its back wall (DEEP_WALL) and lights it through its mouths only (CaveLight), the darker the
// further in, as much as `dark` says.
//
//     terrain_caves_tests
//
// A floor with a 22 m step under a level 60 m up, two mesas side by side with a cave each, on several
// seeds, and a level over a longer floor, a gallery open at both ends; the layout is built, and the
// terrain description and its scene where the back walls and the caves are checked.
#include "prkos/procgen/terrain/build.hpp"
#include "prkos/procgen/terrain/layout.hpp"
#include "prkos/procgen/terrain/scene.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <string>
#include <vector>

using namespace prkos::terrain;

namespace {
int failures = 0;
void check(bool condition, const std::string& what) {
    if (!condition) {
        std::fprintf(stderr, "FAIL %s\n", what.c_str());
        failures++;
    }
}
std::string num(double v) {
    return std::to_string(std::lround(v));
}
/// The height of the passage of floor S at column i (NaN where it has no gallery).
double passage(const layout::Surface& S, int i) {
    return S.ceil.empty() ? NAN : S.topF[size_t(i)] - S.ceil[size_t(i)];
}
/// Whether two ceilings are the same, NaN (no gallery) included.
bool same(const std::vector<float>& a, const std::vector<float>& b) {
    return std::ranges::equal(a, b,
                              [](float u, float v) { return u == v || (std::isnan(u) && std::isnan(v)); });
}
/// The smallest x of a ring (x, y pairs).
double ringLeft(const Ring& r) {
    double x = INFINITY;
    for (size_t i = 0; i < r.size(); i += 2) {
        x = std::min(x, r[i]);
    }
    return x;
}
} // namespace

int main() {
    const std::vector<std::uint32_t> seeds{5, 11, 37, 101};

    // ---- a shaft: a step of 22 m in a cave floor under a level 60 m up
    for (const std::uint32_t seed : seeds) {
        layout::Params p;
        p.seed = seed;
        p.width = 2000;
        p.height = 2000;
        p.ground = 1900;
        const double low = 1828, high = 1300, step = 955; // the floor: low left of the step, high right
        const std::vector<layout::Curve> curves{{{200, 460}, {1000, 450}, {1800, 460}},
                                                {{300, low}, {950, low}, {960, high}, {1700, high}}};
        const layout::Layout L = layout::generate(curves, p);
        const layout::Surface& S = L.surfs.at(1);
        const std::string run = "shaft, seed " + num(seed) + ": ";
        bool open = true;
        for (int i = int(step) - 40; i <= int(step) - 6; i++) {
            open = open && S.ceil[size_t(i)] < high - 48;
        }
        check(open, run + "next to the step the lower passage rises above the upper floor");
        double far = 0, upper = 0;
        for (int i = 320; i <= 400; i++) { // the shaft's ceiling falls off at 45 degrees: 528 wide
            far = std::max(far, passage(S, i));
        }
        for (int i = 1200; i <= 1500; i++) {
            upper = std::max(upper, passage(S, i));
        }
        check(far <= layout::GALLERY.maxH + 0.5 && far > layout::GALLERY.maxH - 0.5,
              run + "far from the step the lower passage is GALLERY.maxH high (" + num(far) + ")");
        check(upper <= layout::GALLERY.maxH + 0.5,
              run + "the upper passage is at most GALLERY.maxH high (" + num(upper) + ")");
    }

    // ---- caves of their own: two mesas, each over a cave whose floor is its own curve
    for (const std::uint32_t seed : seeds) {
        layout::Params p;
        p.seed = seed;
        p.width = 3000;
        p.height = 1300;
        p.ground = 1200;
        const double split = 1500, floor = 1130;
        const std::vector<layout::Curve> curves{{{100, 900}, {700, 895}, {1300, 900}},
                                                {{200, floor}, {1200, floor}},
                                                {{1700, 900}, {2300, 895}, {2900, 900}},
                                                {{1800, floor}, {2800, floor}}};
        const std::string run = "caves, seed " + num(seed) + ": ";
        const auto median = [](const layout::Surface& S, int a, int b) {
            std::vector<double> v;
            for (int i = a; i <= b; i++) {
                v.push_back(passage(S, i));
            }
            std::ranges::sort(v);
            return v[v.size() / 2];
        };
        const layout::Layout base = layout::generate(curves, p);
        std::vector<layout::CurveParams> own(4);
        own[1].clearance = 60;
        own[1].hang = 1;
        const layout::Layout low = layout::generate(curves, p, own);
        own[1].clearance = 150;
        const layout::Layout high = layout::generate(curves, p, own);
        const double m0 = median(base.surfs[1], 400, 1000), m1 = median(low.surfs[1], 400, 1000),
                     m2 = median(high.surfs[1], 400, 1000);
        check(std::abs(m1 - 60) < 10 && std::abs(m2 - 150) < 10 && std::abs(m0 - 60) > 20,
              run + "the floor curve's clearance sets its passage (" + num(m0) + ", " + num(m1) + ", " +
                  num(m2) + ")");
        check(same(base.surfs[3].ceil, low.surfs[3].ceil) && same(low.surfs[3].ceil, high.surfs[3].ceil),
              run + "the other cave keeps its ceiling");
        const auto openingsRight = [&](const layout::Layout& L) {
            std::vector<double> xs;
            for (const layout::Void& v : L.openings) {
                if (v.cx > split) {
                    xs.push_back(v.cx);
                }
            }
            return xs;
        };
        check(openingsRight(low) == openingsRight(high),
              run + "the other cave keeps the openings of its back wall");
    }

    // ---- a closed cave: back wall openness 0 on one floor curve, the other cave keeps its pillars
    {
        layout::Params p;
        p.seed = 37;
        p.width = 3000;
        p.height = 1300;
        p.ground = 1200;
        const double split = 1500;
        const std::vector<layout::Curve> curves{{{100, 700}, {700, 695}, {1300, 700}},
                                                {{200, 1130}, {1200, 1130}},
                                                {{1700, 700}, {2300, 695}, {2900, 700}},
                                                {{1800, 1130}, {2800, 1130}}};
        std::vector<layout::CurveParams> own(4);
        own[1].backOpen = 0;
        const Description terrain = build(layout::generate(curves, p, own));
        int left = 0, right = 0;
        for (const Hole& h : terrain.parts.recess.holes) {
            (ringLeft(h.ring) < split ? left : right)++;
        }
        check(left == 0 && right > 0, "closed cave: no openings in its back wall, the other has them (" +
                                          num(left) + ", " + num(right) + ")");
    }

    // ---- a dark cave: a level over a longer floor, its gallery open at both ends
    {
        layout::Params p;
        p.seed = 37;
        p.width = 2400;
        p.height = 1080;
        p.ground = 960;
        const std::vector<layout::Curve> curves{{{600, 360}, {1200, 348}, {1800, 360}},
                                                {{240, 888}, {2160, 888}}};
        const auto terrainOf = [&](std::optional<double> dark) {
            std::vector<layout::CurveParams> own(2);
            own[1].dark = dark;
            return build(layout::generate(curves, p, own));
        };
        const Description open = terrainOf(std::nullopt), cave = terrainOf(1), dim = terrainOf(0.5);
        check(open.parts.caves.empty(), "dark cave: a gallery is open unless its floor sets dark");
        check(cave.parts.caves.size() == 1 && cave.parts.caves[0].amount == 1 &&
                  !cave.parts.caves[0].rings.empty(),
              "dark cave: the gallery of a floor with dark 1 is one cave");
        // the same rock: only the caves and the curve's values differ
        Description same = cave;
        same.parts.caves.clear();
        same.source.curveParams.clear();
        check(toJson(same) == toJson(open), "dark cave: dark changes no rock");
        const Description read = fromJson(toJson(cave));
        check(read.parts.caves.size() == 1 && read.parts.caves[0].amount == 1 &&
                  read.parts.caves[0].rings == cave.parts.caves[0].rings && toJson(read) == toJson(cave),
              "dark cave: the caves survive JSON");

        // the scene: the rock behind the back wall, and the light
        const scene::Scene plain = scene::build(open), dark = scene::build(cave), half = scene::build(dim);
        const auto deep = [](const scene::Scene& S) {
            return std::ranges::count_if(S.prisms,
                                         [](const scene::Prism& q) { return q.kind == scene::KIND.DEEP; });
        };
        check(deep(plain) == 0 && plain.caves.w == 0 && plain.prisms.size() + 1 == dark.prisms.size(),
              "dark cave: an open gallery has nothing behind its back wall");
        for (const scene::Prism& q : dark.prisms) {
            if (q.kind == scene::KIND.DEEP) {
                check(q.z == cave.parts.recess.z + cave.parts.recess.depth + scene::DEEP_WALL.gap &&
                          q.front == cave.parts.caves[0].rings,
                      "dark cave: the rock behind the back wall has the cave's outline, further back");
            }
        }
        // along the row with the most open space: the middle darker than the mouths, the sun only near them
        const scene::CaveLight& C = dark.caves;
        int row = -1, most = 0;
        for (int j = 0; j < C.h; j++) {
            int n = 0;
            for (int i = 0; i < C.w; i++) {
                n += C.open[size_t(j) * size_t(C.w) + size_t(i)];
            }
            if (n > most) {
                most = n;
                row = j;
            }
        }
        check(row >= 0 && most > 20, "dark cave: the cave has open space");
        if (row >= 0) {
            int first = C.w, last = -1;
            for (int i = 0; i < C.w; i++) {
                if (C.open[size_t(row) * size_t(C.w) + size_t(i)]) {
                    first = std::min(first, i);
                    last = std::max(last, i);
                }
            }
            const double y = C.y0 + row * C.cell, xMid = C.x0 + (first + last) / 2.0 * C.cell;
            const scene::CaveLight::Sample left = C.at(C.x0 + first * C.cell, y),
                                           right = C.at(C.x0 + last * C.cell, y), mid = C.at(xMid, y);
            check(mid.open && mid.sky < 0.8 && left.sky > mid.sky + 0.2 && right.sky > mid.sky + 0.2,
                  "dark cave: the light of the sky falls off from its mouths (" + std::to_string(left.sky) +
                      ", " + std::to_string(mid.sky) + ", " + std::to_string(right.sky) + ")");
            check(mid.sun == 0, "dark cave: no sunlight in its middle under the level above");
            const scene::CaveLight::Sample halfway = half.caves.at(xMid, y);
            check(std::abs(halfway.sky - (1 - 0.5 * (1 - mid.sky))) < 0.02 &&
                      std::abs(halfway.sun - (1 - 0.5 * (1 - mid.sun))) < 0.02,
                  "dark cave: dark 0.5 takes half the light dark 1 takes");
        }
        const scene::CaveLight::Sample outside = C.at(0, 0);
        check(outside.sky == 1 && outside.sun == 1 && !outside.open,
              "dark cave: no change outside the caves");
    }

    if (failures) {
        std::fprintf(stderr, "%d failures\n", failures);
        return 1;
    }
    std::puts("terrain caves: all checks passed");
    return 0;
}
