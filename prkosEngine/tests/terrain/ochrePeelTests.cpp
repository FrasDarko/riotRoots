// The peeled rock of the OchreV1 look (prkos/procgen/terrainPaint/peel.hpp) on the specification's test
// world:
//
//     terrain_ochre_peel_tests
//
// - the profile of an edge: the floor at its depth, nothing outside, 30 % of an outline lifted, 40 % sharp
// and
//   30 % soft, crumbling without a lifted edge, the slopes are those of the height, also seen from afar;
// - the candidates by class before they join, and 3 to 6 % of the rock bare at the default amount over the
//   seeds 0..19;
// - painted: nothing at amount 0; away from the patches the same bytes as without them; none on walk plates;
//   a light from the other side turns lit and shaded edges around and leaves the albedo and the masks; the
//   same bytes in tiles;
// - a palette or a light takes the outlines over from the scene before, another seed or amount does not.
#include "prkos/procgen/terrainPaint/ochre.hpp"
#include "prkos/procgen/terrainPaint/painter.hpp"
#include "prkos/procgen/terrainPaint/peel.hpp"

#include "prkos/procgen/terrain/build.hpp"
#include "prkos/procgen/terrain/description.hpp"
#include "prkos/procgen/terrain/layout.hpp"
#include "prkos/procgen/terrain/parallel.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

using namespace prkos::terrain;
using namespace prkos::terrain::paint;

namespace {
int failures = 0;
void check(bool ok, const std::string& what) {
    if (!ok) {
        std::fprintf(stderr, "FAIL %s\n", what.c_str());
        failures++;
    }
}
constexpr double worldW = 2400, worldH = 1440;
/// The specification's test world (section 9 A): two walk curves and a gallery floor.
Description describe(std::uint32_t seed) {
    layout::Params p;
    p.seed = seed;
    p.width = worldW;
    p.height = worldH;
    p.ground = 1320;
    const std::vector<layout::Curve> curves{
        {{96, 720}, {480, 720}}, {{696, 240}, {2256, 240}}, {{720, 840}, {2184, 840}}};
    BuildOptions o;
    o.visual = VisualParamsV2{};
    o.worldOriginM = {-130, 40}; // (somewhere in a level, also left of its origin)
    o.surfaceIds = {11, 22, 33};
    return build(layout::generate(curves, p), o);
}
struct Look {
    double peel = VisualParamsV2{}.peel;
    std::uint32_t palette = 0;
    double light = 25;
};
scene::Scene sceneOf(const Description& d, const Look& look = {}) {
    scene::Options options;
    options.look.emplace().paletteId = look.palette;
    options.look->peel = look.peel;
    options.lightAngle = look.light;
    return scene::build(d, options);
}
PreparedScene prepared(const Description& d, const Look& look = {}, const PreparedScene* previous = nullptr) {
    return prepare(sceneOf(d, look), nullptr, previous);
}
TileRequest request(double x, double y, double w, double h, double scale, Mode mode = Mode::Material,
                    MaskView mask = MaskView::Pigment) {
    TileRequest r;
    r.worldX = x;
    r.worldY = y;
    r.worldWidth = w;
    r.worldHeight = h;
    r.pixelsPerUnit = scale;
    r.mode = mode;
    r.mask = mask;
    return r;
}

// ---- the profile
peel::Patch artificial() {
    peel::Patch p;
    p.kind = 2;
    p.depthM = 0.025;
    p.widthM = 0.5;
    p.sharpM = 0.02;
    p.softM = 0.20;
    p.lipM = 0.045;
    p.lipHeightM = 0.008;
    p.outlineM = 3;
    return p;
}
void profile() {
    const peel::Patch p = artificial();
    for (const double pixel : {0.0, 1 / 58.5, 1 / 16.3}) {
        const std::array<double, 2> reach = peel::reach(p, pixel);
        double worst = 0;
        bool floor = true, outside = true;
        for (int k = 0; k < 200; k++) {
            const double s = k / 200.0;
            floor = floor && std::abs(peel::reliefAt(p, reach[1], s, pixel).height + 0.025) < 1e-12;
            const peel::Relief out = peel::reliefAt(p, -reach[0], s, pixel);
            outside = outside && out.height == 0 && out.cut == 0 && out.lip == 0;
            const double w = 0.6 * k / 200 - 0.1, h = 1e-6;
            const double slope =
                (peel::reliefAt(p, w + h, 0.4, pixel).height - peel::reliefAt(p, w - h, 0.4, pixel).height) /
                (2 * h);
            worst = std::max(worst, std::abs(slope - peel::reliefAt(p, w, 0.4, pixel).across));
        }
        const std::string at = " with pixels of " + std::to_string(pixel) + " m";
        check(floor, "the floor lies 0.025 m deep" + at);
        check(outside, "nothing outside the reach" + at);
        check(worst < 1e-3, "the slope is that of the height" + at + ": " + std::to_string(worst));
    }
    check(peel::reliefAt(p, 0, 0.15, 0).height > 0, "a lifted edge stands above the rock");
    check(peel::reliefAt(p, 0.02, 0.5, 0).cut == 1 && peel::reliefAt(p, 0.02, 0.85, 0).cut < 0.1,
          "a sharp edge falls within 0.02 m, a soft one does not");
    for (const int kind : {0, 1}) {
        double raised = 0, soft = 0, jump = 0;
        peel::Rim before = peel::rimAt(kind, -0.0005);
        for (int k = 0; k < 1000; k++) {
            const peel::Rim r = peel::rimAt(kind, (k + 0.5) / 1000);
            raised += r.raised / 1000;
            soft += r.soft / 1000;
            jump = std::max({jump, std::abs(r.raised - before.raised), std::abs(r.soft - before.soft)});
            check(r.raised >= 0 && r.soft >= 0 && r.raised + r.soft <= 1 + 1e-12,
                  "the kinds of edge share 1");
            before = r;
        }
        const std::array<double, 2> want = kind == 0 ? std::array{0.0, 3.0 / 7} : std::array{0.30, 0.30};
        check(std::abs(raised - want[0]) < 0.002 && std::abs(soft - want[1]) < 0.002,
              "the shares of the kinds of edge: " + std::to_string(raised) + ", " + std::to_string(soft));
        check(jump < 0.1, "one kind of edge becomes another gradually: " + std::to_string(jump));
    }
    peel::Surroundings inside, edge;
    edge.plateM = 0;
    check(peel::likelihood(inside) == 0.15 && peel::likelihood(edge) == 1,
          "rock breaks off at the edge of a plate rather than inside hard rock");
}

// ---- how much is bare
void coverage() {
    std::array<double, 3> kept{};
    double bare = 0, rock = 0, least = 1, most = 0, ms = 0;
    for (std::uint32_t seed = 0; seed < 20; seed++) {
        const PreparedScene scene = prepared(describe(seed));
        const PeelStats stats = peelStats(scene);
        for (std::size_t k = 0; k < 3; k++) {
            kept[k] += stats.candidates[k];
        }
        ms = std::max(ms, stats.milliseconds);
        constexpr int side = 480, nx = static_cast<int>(worldW) / side, ny = static_cast<int>(worldH) / side;
        std::array<std::array<double, 2>, nx * ny> sums{};
        parallelRanges(
            nx * ny, 1,
            [&](int begin, int end) {
                PaintContext context;
                Image cut, kind;
                for (int t = begin; t < end; t++) {
                    TileRequest r = request((t % nx) * side, (t / nx) * side, side, side, 1, Mode::Mask);
                    r.shadows = false;
                    paintTile(scene, r, context, cut);
                    r.mask = MaskView::PeelKind;
                    paintTile(scene, r, context, kind);
                    auto& sum = sums[static_cast<std::size_t>(t)];
                    for (std::size_t i = 0; i < cut.rgba.size(); i += 4) {
                        if (kind.rgba[i + 3] == 255 && kind.rgba[i] != 0) { // (rock that could peel)
                            sum[0] += cut.rgba[i + 2] / 255.0;
                            sum[1] += 1;
                        }
                    }
                }
            },
            4);
        double b = 0, a = 0;
        for (const auto& s : sums) {
            b += s[0];
            a += s[1];
        }
        bare += b;
        rock += a;
        least = std::min(least, b / a);
        most = std::max(most, b / a);
    }
    const double all = kept[0] + kept[1] + kept[2], share = bare / rock;
    std::printf("bare: %.2f %% of the rock (%.2f to %.2f by seed); candidates %.1f / %.1f / %.1f %%; "
                "grown in at most %.0f ms\n",
                100 * share, 100 * least, 100 * most, 100 * kept[0] / all, 100 * kept[1] / all,
                100 * kept[2] / all, ms);
    check(share >= 0.03 && share <= 0.06, "3 to 6 % of the rock is bare: " + std::to_string(share));
    check(std::abs(kept[0] / all - 0.60) < 0.03 && std::abs(kept[1] / all - 0.30) < 0.03 &&
              std::abs(kept[2] / all - 0.10) < 0.02,
          "60, 30 and 10 % of the candidates by class");
}

// ---- painted
constexpr double viewX = 1500, viewY = 280, viewW = 480, viewH = 330, viewS = 2;
Image view(const PreparedScene& scene, Mode mode, MaskView mask = MaskView::Pigment) {
    return paintTile(scene, request(viewX, viewY, viewW, viewH, viewS, mode, mask));
}
void painted(const Description& d) {
    const PreparedScene with = prepared(d), without = prepared(d, {.peel = 0});
    const Image bare = view(without, Mode::Mask), level = view(without, Mode::Mask, MaskView::PeelHeight);
    bool none = peelStats(without).patches == 0;
    for (std::size_t i = 0; i < bare.rgba.size(); i += 4) {
        none = none && bare.rgba[i + 2] == 0 && (level.rgba[i + 3] == 0 || level.rgba[i] == 128);
    }
    check(none, "at amount 0 nothing is bare and nothing has a height");

    // away from the patches: the same bytes as without them; on a walk plate there are none
    const Image a = view(with, Mode::Material), b = view(without, Mode::Material);
    const Image distance = view(with, Mode::Mask, MaskView::PeelDistance),
                cut = view(with, Mode::Mask, MaskView::Pigment),
                kind = view(with, Mode::Mask, MaskView::PeelKind), parts = view(with, Mode::Parts);
    std::size_t away = 0, changed = 0, inside = 0, onWalk = 0;
    for (std::size_t i = 0; i < a.rgba.size(); i += 4) {
        inside += cut.rgba[i + 2] == 255;
        onWalk += kind.rgba[i] == 0 && cut.rgba[i + 2] != 0;
        if (distance.rgba[i] == 0 && cut.rgba[i + 2] == 0) {
            away++;
            changed += !std::equal(a.rgba.begin() + static_cast<std::ptrdiff_t>(i),
                                   a.rgba.begin() + static_cast<std::ptrdiff_t>(i) + 4,
                                   b.rgba.begin() + static_cast<std::ptrdiff_t>(i));
        }
    }
    check(inside > 2000 && away > a.rgba.size() / 8, "the view has patches and rock without them");
    check(changed == 0, "away from the patches the material is unchanged: " + std::to_string(changed));
    check(onWalk == 0, "only rock peels: " + std::to_string(onWalk));
    check(parts.rgba == view(without, Mode::Parts).rgba, "the parts of the rock stay");

    // a light from the other side
    const PreparedScene other = prepared(d, {.light = -25}),
                        otherWithout = prepared(d, {.peel = 0, .light = -25});
    check(view(with, Mode::Mask, MaskView::Albedo).rgba == view(other, Mode::Mask, MaskView::Albedo).rgba &&
              cut.rgba == view(other, Mode::Mask).rgba &&
              view(with, Mode::Mask, MaskView::Normal).rgba == view(other, Mode::Mask, MaskView::Normal).rgba,
          "the light does not move the albedo, the masks or the normals");
    const Image c = view(other, Mode::Clay), e = view(otherWithout, Mode::Clay);
    const Image ca = view(with, Mode::Clay), cb = view(without, Mode::Clay);
    std::size_t edges = 0, fromLeft = 0, fromRight = 0;
    for (std::size_t i = 0; i < a.rgba.size(); i += 4) {
        if (cut.rgba[i + 2] > 25 && cut.rgba[i + 2] < 230) {
            const int left = ca.rgba[i] - cb.rgba[i], right = c.rgba[i] - e.rgba[i];
            edges++;
            fromLeft += left > right + 8;
            fromRight += right > left + 8;
        }
    }
    std::printf("edges: %zu pixels, %zu brighter with the light from the left, %zu from the right\n", edges,
                fromLeft, fromRight);
    check(edges > 500 && fromLeft * 10 > edges && fromRight * 10 > edges,
          "the light from the other side turns the lit and the shaded edges around");

    // tiles
    for (const bool mask : {false, true}) {
        const Mode mode = mask ? Mode::Mask : Mode::Material;
        const Image whole = paintTile(with, request(1500, 280, 256, 256, 2, mode, MaskView::PeelHeight));
        bool same = true;
        for (int k = 0; k < 4; k++) {
            const int tx = (k % 2) * 256, ty = (k / 2) * 256;
            const Image tile = paintTile(
                with, request(1500 + tx / 2.0, 280 + ty / 2.0, 128, 128, 2, mode, MaskView::PeelHeight));
            for (int y = 0; y < tile.height; y++) {
                same = same &&
                       std::equal(tile.rgba.begin() + static_cast<std::ptrdiff_t>(y) * tile.width * 4,
                                  tile.rgba.begin() + static_cast<std::ptrdiff_t>(y + 1) * tile.width * 4,
                                  whole.rgba.begin() +
                                      (static_cast<std::ptrdiff_t>(ty + y) * whole.width + tx) * 4);
            }
        }
        check(same,
              std::string("the tiles paint the picture in one piece: ") + (mask ? "height" : "picture"));
    }
}

// ---- what grows the outlines again
void reuse(const Description& d) {
    const PreparedScene first = prepared(d);
    check(!peelStats(first).reused && peelStats(first).patches > 0, "the first scene grows its patches");
    const PreparedScene palette = prepared(d, {.palette = 2}, &first),
                        light = prepared(d, {.light = -40}, &first),
                        amount = prepared(d, {.peel = 0.5}, &first), again = prepared(d),
                        seed = prepared(describe(6), {}, &first);
    check(peelStats(palette).reused && peelStats(light).reused, "a palette and a light keep the outlines");
    check(!peelStats(amount).reused && !peelStats(seed).reused, "another amount or seed grows them again");
    check(peelStats(amount).patches > peelStats(first).patches, "a higher amount peels more");
    const Image height = view(first, Mode::Mask, MaskView::PeelHeight);
    check(height.rgba == view(palette, Mode::Mask, MaskView::PeelHeight).rgba &&
              height.rgba == view(again, Mode::Mask, MaskView::PeelHeight).rgba,
          "the same height with another palette and grown twice");
    check(height.rgba != view(seed, Mode::Mask, MaskView::PeelHeight).rgba, "another seed, other patches");
    check(view(first, Mode::Material).rgba != view(palette, Mode::Material).rgba,
          "a palette changes the colours");
}
} // namespace

int main() {
    profile();
    const Description d = describe(5);
    painted(d);
    reuse(d);
    coverage();
    if (failures > 0) {
        std::fprintf(stderr, "%d checks failed\n", failures);
        return 1;
    }
    std::puts("terrain ochre peel: ok");
    return 0;
}
