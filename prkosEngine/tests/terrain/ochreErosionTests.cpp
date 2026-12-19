// The weathering of the OchreV1 look on the specification's test world:
//
//     terrain_ochre_erosion_tests
//
// - the visual erosion of the body's front face (ochre::erosionAt): the intensity of each side of the air,
//   and as the painter measures it 0 on a walk line, a narrow pillar spared, the same bytes in tiles;
// - a palette changes the colours only: the masks are the same bytes with the palettes 0, 1, 2, 3, 0.
#include "prkos/procgen/terrainPaint/ochre.hpp"
#include "prkos/procgen/terrainPaint/painter.hpp"

#include "prkos/procgen/terrain/build.hpp"
#include "prkos/procgen/terrain/description.hpp"
#include "prkos/procgen/terrain/layout.hpp"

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
/// The specification's test world (section 9 A): 2400 x 1440 units, two walk curves and a gallery floor.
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
BuildOptions ochreOptions() {
    BuildOptions o;
    o.visual = VisualParamsV2{};
    o.worldOriginM = {-130, 40}; // (somewhere in a level, also left of its origin)
    o.surfaceIds = {11, 22, 33};
    return o;
}

// ---- the painter
scene::Scene sceneOf(const Description& d, std::uint32_t palette = 0) {
    scene::Options options;
    options.look.emplace().paletteId = palette;
    return scene::build(d, options);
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

// a palette changes the colours, not the masks
void palettes(const Description& d) {
    const std::array<std::uint32_t, 5> order{0, 1, 2, 3, 0};
    const TileRequest picture = request(700, 300, 900, 500, 1);
    std::vector<Image> pictures;
    std::vector<std::vector<Image>> masks;
    for (const std::uint32_t id : order) {
        const PreparedScene prepared = prepare(sceneOf(d, id), nullptr);
        pictures.push_back(paintTile(prepared, picture));
        std::vector<Image>& views = masks.emplace_back();
        for (const MaskView view : {MaskView::Pigment, MaskView::Exposure, MaskView::Erosion}) {
            views.push_back(paintTile(prepared, request(700, 300, 900, 500, 1, Mode::Mask, view)));
        }
    }
    bool same = true;
    for (std::size_t k = 1; k < order.size(); k++) {
        for (std::size_t v = 0; v < masks[k].size(); v++) {
            same = same && masks[k][v].rgba == masks[0][v].rgba;
        }
    }
    check(same, "the masks are the same bytes with the palettes 0, 1, 2, 3, 0");
    check(pictures.front().rgba == pictures.back().rgba,
          "palette 0 paints the same picture before and after");
    check(pictures[1].rgba != pictures[0].rgba, "another palette paints other colours");
}

// ---- the visual erosion of the body's front face
// the rule: the intensity of each side of the air, its reach into the rock, narrow pillars and walk lines
void erosionRule() {
    const auto at = [](double tx, double ty, double under = 0, double distance = 0, double thickness = 3,
                       double walk = 1e9) {
        ochre::AirSample a;
        a.distanceM = distance;
        a.toAir = {tx, ty};
        a.thicknessM = thickness;
        a.under = under;
        a.walkM = walk;
        return ochre::erosionAt(a);
    };
    const double c = std::sqrt(0.5);
    check(at(1, 0) == 1 && at(-1, 0) == 1, "beside the air 1");
    const auto near = [](double a, double b) { return std::abs(a - b) < 1e-6; };
    check(near(at(c, c, 0.3), 0.7) && near(at(c, -c), 0.7) && near(at(0, -1), 0.7), "oblique and above 0.7");
    check(near(at(0, 1, ochre::undersideAt(true, 3)), 0.3), "under a ceiling 0.3");
    check(near(at(0, 1, ochre::undersideAt(false, 5)), 0.4), "inside an arch 0.4");
    check(near(at(0, 1, ochre::undersideAt(false, 20)), 0.5), "under an overhang 0.5");
    check(at(1, 0, 0, 0, 3, 0) == 0 && at(1, 0, 0, 0, 3, 0.15) < 1 && at(1, 0, 0, 0, 3, 0.3) == 1,
          "0 on a walk line, rising over 0.3 m");
    check(at(1, 0, 0, 0, 0.25) == 0 && at(1, 0, 0, 0, 0.4) < 0.15 && at(1, 0, 0, 0, 1) == 1,
          "narrow pillars spared");
    check(at(1, 0, 0, 0.5) < 1 && at(1, 0, 0, 0.5) > 0 && at(1, 0, 0, 1.5) == 0,
          "the wear fades into the rock");
}

// the strength the painter measures (MaskView::Erosion, red) on two pillars put into the sky of a terrain:
// one 0.4 m wide, one 3 m wide with a walk line across it
void erosionPainted(Description d) {
    const double top = 200, bottom = 392, line = 296.5;
    const auto pillar = [&](double x0, double x1) {
        d.parts.body.rings.push_back({x0, top, x1, top, x1, bottom, x0, bottom});
    };
    pillar(150, 159.6);
    pillar(300, 372);
    d.walkable.lines.push_back({290, line, 382, line});
    const PreparedScene prepared = prepare(sceneOf(d), nullptr);
    const double x0 = 100, y0 = 180;
    const Image m = paintTile(prepared, request(x0, y0, 320, 230, 1, Mode::Mask, MaskView::Erosion));
    const auto red = [&](double wx, double wy) {
        const int x = static_cast<int>(std::floor(wx - x0)), y = static_cast<int>(std::floor(wy - y0));
        return m.rgba[(static_cast<std::size_t>(y) * m.width + x) * 4] / 255.0;
    };
    // (away from the ends of the pillars, where the air above and below is near)
    double narrow = 0, wide = 0, onLine = 0, nearLine = 1, offLine = 0;
    for (double wy = top + 48.5; wy < bottom - 48; wy++) {
        for (double wx = 150.5; wx < 159.6; wx++) {
            narrow = std::max(narrow, red(wx, wy));
        }
        wide = std::max(wide, red(300.5, wy));
    }
    for (double wx = 300.5; wx < 372; wx++) {
        onLine = std::max(onLine, red(wx, line));
    }
    nearLine = red(300.5, line + 3);
    offLine = red(300.5, line + 12);
    std::printf(
        "erosion: the side of a wide pillar %.3f, a narrow pillar %.3f, 0.125 m off a walk line %.3f\n", wide,
        narrow, nearLine);
    check(wide > 0.9, "the side of a wide pillar is worn in full: " + std::to_string(wide));
    check(narrow < 0.2 * wide, "a pillar 0.4 m wide is spared: " + std::to_string(narrow));
    check(onLine == 0, "no wear on a walk line: " + std::to_string(onLine));
    check(nearLine < 0.5 * offLine && offLine > 0.9,
          "less wear near it: " + std::to_string(nearLine) + " against " + std::to_string(offLine));
}

// the strength and the picture do not depend on how the view is cut into tiles (scale 1: the very same bytes)
void erosionTiles(const Description& d) {
    const PreparedScene prepared = prepare(sceneOf(d), nullptr);
    for (const Mode mode : {Mode::Material, Mode::Mask}) {
        const Image whole = paintTile(prepared, request(900, 900, 256, 256, 1, mode, MaskView::Erosion));
        bool same = true;
        for (int k = 0; k < 4; k++) {
            const int tx = (k % 2) * 128, ty = (k / 2) * 128;
            const Image tile =
                paintTile(prepared, request(900 + tx, 900 + ty, 128, 128, 1, mode, MaskView::Erosion));
            for (int y = 0; y < tile.height; y++) {
                same = same &&
                       std::equal(tile.rgba.begin() + static_cast<std::ptrdiff_t>(y) * tile.width * 4,
                                  tile.rgba.begin() + static_cast<std::ptrdiff_t>(y + 1) * tile.width * 4,
                                  whole.rgba.begin() +
                                      (static_cast<std::ptrdiff_t>(ty + y) * whole.width + tx) * 4);
            }
        }
        check(same, std::string("the tiles paint the picture in one piece: ") +
                        (mode == Mode::Mask ? "erosion mask" : "picture"));
    }
}
} // namespace

int main() {
    erosionRule();
    const Description d = build(layoutOf(3), ochreOptions());
    palettes(d);
    erosionPainted(d);
    erosionTiles(d);
    if (failures > 0) {
        std::fprintf(stderr, "%d checks failed\n", failures);
        return 1;
    }
    std::puts("terrain ochre erosion: ok");
    return 0;
}
