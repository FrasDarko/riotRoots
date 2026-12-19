// The weathering of the OchreV1 look on the specification's test world:
//
//     terrain_ochre_erosion_tests
//
// - the peeled patches of the body (plates::OchrePeelTable, Parts::peels) over the seeds 0..19: 0.5 to 4 m,
//   0.25 m off every opening, never on a walk plate, 1 to 3 per 100 m2; collision and walk lines as in
//   Legacy, which has none; the same bytes twice, the JSON round trip and the merge keep them;
// - how the painter shows them (ochre::peelAt): the layer under the coat, no old paint, the narrow shadow of
//   the sharp edge and the soft opposite edge;
// - the visual erosion of the body's front face (ochre::erosionAt): the intensity of each side of the air,
//   and as the painter measures it 0 on a walk line, a narrow pillar spared, the same bytes in tiles;
// - a palette changes the colours only: the masks are the same bytes with the palettes 0, 1, 2, 3, 0.
#include "prkos/procgen/terrainPaint/ochre.hpp"
#include "prkos/procgen/terrainPaint/painter.hpp"

#include "prkos/procgen/terrain/build.hpp"
#include "prkos/procgen/terrain/description.hpp"
#include "prkos/procgen/terrain/layout.hpp"
#include "prkos/procgen/terrain/merge.hpp"
#include "prkos/procgen/terrain/plates.hpp"
#include "prkos/procgen/terrain/scene.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <limits>
#include <string>
#include <vector>

using namespace prkos::terrain;
using namespace prkos::terrain::paint;

namespace {
constexpr double perM = visual::unitsPerMetre;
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

// distance of (x, y) to the outline of r
double toOutline(const Ring& r, double x, double y) {
    double d = std::numeric_limits<double>::infinity();
    const std::size_t n = r.size() / 2;
    for (std::size_t i = 0; i < n; i++) {
        const double ax = r[2 * i], ay = r[2 * i + 1], bx = r[2 * ((i + 1) % n)],
                     by = r[2 * ((i + 1) % n) + 1];
        const double dx = bx - ax, dy = by - ay, l = dx * dx + dy * dy;
        const double t = l > 0 ? std::clamp(((x - ax) * dx + (y - ay) * dy) / l, 0.0, 1.0) : 0;
        d = std::min(d, std::hypot(x - ax - t * dx, y - ay - t * dy));
    }
    return d;
}
// the least distance between the outlines of two rings (a vertex of one of them is nearest), 0 when one
// reaches into the other
double between(const Ring& a, const Ring& b) {
    double d = std::numeric_limits<double>::infinity();
    for (int pass = 0; pass < 2; pass++) {
        const Ring& p = pass ? b : a;
        const Ring& q = pass ? a : b;
        for (std::size_t i = 0; i + 1 < p.size(); i += 2) {
            if (core::pointInRings({q}, p[i], p[i + 1])) {
                return 0;
            }
            d = std::min(d, toOutline(q, p[i], p[i + 1]));
        }
    }
    return d;
}
double across(const Ring& r) {
    double best = 0;
    for (std::size_t i = 0; i < r.size(); i += 2) {
        for (std::size_t j = i + 2; j < r.size(); j += 2) {
            best = std::max(best, std::hypot(r[j] - r[i], r[j + 1] - r[i + 1]));
        }
    }
    return best;
}
const Ring& outline(const Hole& h) {
    return h.rim && !h.rim->empty() ? (*h.rim)[0].ring : h.ring;
}
// square metres of the body's front face: its rings less its openings
double frontAreaM2(const Description& d) {
    double a = 0;
    for (const Ring& r : d.parts.body.rings) {
        a += core::ringArea(r);
    }
    for (const Hole& h : d.parts.body.holes) {
        a -= std::abs(core::ringArea(outline(h)));
    }
    return a / (perM * perM);
}

// ---- the peeled patches over the seeds 0..19, and what Legacy keeps
void patches() {
    int count = 0;
    double area = 0, small = 0;
    for (std::uint32_t s = 0; s < 20; s++) {
        const layout::Layout L = layoutOf(s);
        const Description legacy = build(L), d = build(L, ochreOptions());
        const std::string seed = "seed " + std::to_string(s) + ": ";
        check(legacy.parts.peels.empty() && toJson(legacy).find("\"peels\"") == std::string::npos,
              seed + "Legacy has no peeled patches and writes none");
        check(d.collision.rings == legacy.collision.rings && d.walkable.lines == legacy.walkable.lines,
              seed + "collision and walk lines are those of Legacy");
        area += frontAreaM2(d);
        for (const Peel& p : d.parts.peels) {
            count++;
            const double size = across(p.ring) / perM;
            small += size < 1.5 ? 1 : 0;
            check(size >= 0.5 && size <= 4, seed + "a patch is 0.5 to 4 m across: " + std::to_string(size));
            check(core::ringArea(p.ring) > 0, seed + "a patch's outline is clockwise");
            check(p.lip >= -140 && p.lip <= -40, seed + "the sharp edge faces up: " + std::to_string(p.lip));
            double clear = std::numeric_limits<double>::infinity();
            for (const Hole& h : d.parts.body.holes) {
                clear = std::min(clear, between(p.ring, outline(h)));
            }
            check(clear >= 0.25 * perM,
                  seed + "a patch keeps 0.25 m off every opening: " + std::to_string(clear));
            for (const Plate& q : d.parts.plates) {
                if (q.kind == PlateKind::Cap || q.kind == PlateKind::CapLow ||
                    q.kind == PlateKind::CapRaised) {
                    check(between(p.ring, q.ring) > 0, seed + "no patch lies on a walk plate");
                }
            }
            for (const Peel& other : d.parts.peels) {
                check(&other == &p || between(p.ring, other.ring) > 0, seed + "two patches do not overlap");
            }
        }
    }
    const double density = 100 * count / area;
    std::printf("peeled patches: %d on %.0f m2 of front face, %.2f per 100 m2, %.0f %% under 1.5 m\n", count,
                area, density, 100 * small / std::max(1, count));
    check(density >= 1 && density <= 3, "1 to 3 patches per 100 m2: " + std::to_string(density));
    check(small * 2 > count, "most patches are small");
}

// ---- the description: determinism, JSON, merge
void description() {
    const layout::Layout L = layoutOf(3);
    const Description d = build(L, ochreOptions());
    check(!d.parts.peels.empty(), "the terrain has peeled patches");
    check(toJson(d) == toJson(build(L, ochreOptions())), "the same input gives the same bytes");
    const Description back = fromJson(toJson(d));
    check(back.parts.peels == d.parts.peels, "the JSON form keeps the patches");
    check(toJson(back) == toJson(d), "and writes them back as read");
    // a patch moves with its piece; the patches of the pieces follow each other
    const Description other = build(layoutOf(4), ochreOptions());
    const std::array<Placed, 2> pieces{{{&d, 0, 120}, {&other, 2400, 120}}};
    const Description joined = merge(pieces, {4800, 1560, 1440});
    check(joined.parts.peels.size() == d.parts.peels.size() + other.parts.peels.size(),
          "the merge keeps every patch");
    bool moved = true;
    for (std::size_t k = 0; k < joined.parts.peels.size() && moved; k++) {
        const bool first = k < d.parts.peels.size();
        const Peel& from = first ? d.parts.peels[k] : other.parts.peels[k - d.parts.peels.size()];
        const Peel& to = joined.parts.peels[k];
        moved = to.lip == from.lip && to.cellI == from.cellI && to.cellJ == from.cellJ &&
                to.ring.size() == from.ring.size();
        for (std::size_t i = 0; i < to.ring.size() && moved; i += 2) {
            moved = to.ring[i] == core::r2(from.ring[i] + (first ? 0 : 2400)) &&
                    to.ring[i + 1] == core::r2(from.ring[i + 1] + 120);
        }
    }
    check(moved, "a patch moves with its piece");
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

// the rule of a patch
void peelRule() {
    const double soft = ochre::peelSoftM(2), pixel = 1 / 58.5;
    check(ochre::peelAt(0, 1, soft, pixel).reveal == 0 && ochre::peelAt(0, 0, soft, pixel).reveal == 0,
          "at its outline a patch still has its coat");
    check(ochre::peelAt(0.015, 1, soft, pixel).reveal == 0 &&
              ochre::peelAt(0.015, 1, soft, pixel).shadow == 1,
          "at the sharp edge first the coat's broken edge, in the shadow");
    check(ochre::peelAt(0.04, 1, soft, pixel).reveal == 1 && ochre::peelAt(0.04, 1, soft, pixel).shadow > 0.5,
          "then at once the layer under it, still in the shadow");
    check(ochre::peelAt(0.03, 0, soft, pixel).reveal < 0.5 && ochre::peelAt(soft, 0, soft, pixel).reveal == 1,
          "the opposite edge blends in over its width");
    check(ochre::peelAt(0.01, 1, soft, pixel).shadow == 1 &&
              ochre::peelAt(0.07, 1, soft, pixel).shadow == 0 &&
              ochre::peelAt(0.01, 0, soft, pixel).shadow == 0,
          "a shadow 0.06 m wide along the sharp edge only");
    const double far = ochre::peelAt(0.05, 1, soft, 0.12).shadow; // a pixel of 0.12 m
    check(far > 0.2 && far <= 0.5,
          "zoomed out the shadow is a pixel wide and fainter: " + std::to_string(far));
}

// a patch painted: inside its soft edge the layer under the coat (the mask of the peeled coat full) and no
// old paint, and in the picture lighter than the coat around it
void peelPainted(const Description& d) {
    const Peel* big = nullptr;
    for (const Peel& p : d.parts.peels) {
        if (!big || core::ringArea(p.ring) > core::ringArea(big->ring)) {
            big = &p;
        }
    }
    if (!big) {
        check(false, "the terrain has a patch to paint");
        return;
    }
    const PreparedScene prepared = prepare(sceneOf(d), nullptr);
    const std::array<double, 4> box = core::ringBBox(big->ring);
    const double scale = 2, x0 = std::floor(box[0]) - 12, y0 = std::floor(box[1]) - 12;
    const TileRequest masks =
        request(x0, y0, std::ceil(box[2] - x0) + 12, std::ceil(box[3] - y0) + 12, scale, Mode::Mask);
    const Image m = paintTile(prepared, masks);
    TileRequest lit = masks;
    lit.mode = Mode::Material;
    const Image picture = paintTile(prepared, lit);
    const double soft = ochre::peelSoftM(across(big->ring) / perM) * perM;
    std::size_t deep = 0, exposed = 0, painted = 0;
    double inside = 0, around = 0;
    std::size_t nIn = 0, nAround = 0;
    for (int y = 0; y < m.height; y++) {
        for (int x = 0; x < m.width; x++) {
            const double wx = x0 + (x + 0.5) / scale, wy = y0 + (y + 0.5) / scale;
            const std::size_t i = (static_cast<std::size_t>(y) * m.width + x) * 4;
            if (m.rgba[i + 3] != 255) {
                continue;
            }
            const double edge = toOutline(big->ring, wx, wy);
            const double value = picture.rgba[i] + picture.rgba[i + 1] + picture.rgba[i + 2];
            if (core::pointInRings({big->ring}, wx, wy) && edge > soft + 1) {
                deep++;
                exposed += m.rgba[i + 2] == 255;
                painted += m.rgba[i] != 0;
                inside += value;
                nIn++;
            } else if (!core::pointInRings({big->ring}, wx, wy) && edge > 2 && edge < 12) {
                around += value;
                nAround++;
            }
        }
    }
    check(deep > 200 && exposed == deep, "inside a patch the layer under the coat shows: " +
                                             std::to_string(exposed) + " of " + std::to_string(deep));
    check(painted == 0, "and no old paint: " + std::to_string(painted));
    check(nIn > 0 && nAround > 0 && inside / nIn > around / nAround, "a patch is lighter than its coat");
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
    patches();
    description();
    peelRule();
    erosionRule();
    const Description d = build(layoutOf(3), ochreOptions());
    peelPainted(d);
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
