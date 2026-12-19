// Checks the painter's OchreV1 look (prkos/procgen/terrainPaint/ochre.hpp) on terrains built with it:
//
//     terrain_ochre_paint_tests
//
// - the palettes: every role of every preset in 0..255 and back to the same byte from linear light, the
//   designer's colours replacing exactly their roles;
// - the scene: it carries the look, the bedding and the colours; a blind cavity under a unit deep is not cut;
// - the masks do not depend on the palette: painted with the palettes 0, 1, 2, 3 and 0 again they are the
//   same bytes, and the two pictures with palette 0 are too;
// - painting does not depend on the number of threads;
// - across the seam of two pieces the pigment goes on, and where the second piece is far the masks are those
//   of the first piece alone;
// - a blind cavity is opaque (also when the tunnels have haze), only a see-through opening shows what is
//   behind;
// - a tile's surface lit again as terrain.frag lights it (misc.z = 2) gives its picture;
// - the surface of a mask holds the colours of its picture, for every mask;
// - from 16 to 80 pixels per metre the fine details come in and nothing but them: the openings cover the same
//   rock at every scale.
#include "prkos/procgen/terrainPaint/ochre.hpp"
#include "prkos/procgen/terrainPaint/painter.hpp"

#include "prkos/procgen/terrain/build.hpp"
#include "prkos/procgen/terrain/layout.hpp"
#include "prkos/procgen/terrain/merge.hpp"
#include "prkos/procgen/terrain/scene.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <string>
#include <thread>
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

/// The world of the specification's measurements (section 9 A): 2400 x 1440 units, two walk curves and a
/// gallery floor.
Description ochreTerrain(std::uint32_t seed, double throughRatio = 0.2) {
    layout::Params p;
    p.seed = seed;
    p.width = 2400;
    p.height = 1440;
    p.ground = 1320;
    const std::vector<layout::Curve> curves{
        {{96, 720}, {480, 720}}, {{696, 240}, {2256, 240}}, {{720, 840}, {2184, 840}}};
    BuildOptions o;
    o.visual = VisualParamsV2{};
    o.visual.throughRatio = throughRatio;
    o.worldOriginM = {-130, 40}; // (somewhere in a level, also left of its origin)
    o.surfaceIds = {11, 22, 33};
    return build(layout::generate(curves, p), o);
}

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

// ---- the palettes
void palettes() {
    for (const Palette& preset : PALETTES) {
        for (std::size_t r = 0; r < paletteRoleCount; r++) {
            const Rgb8 c = preset.roles[r];
            const Colour l = ochre::linear(c);
            bool inRange = true;
            for (const double v : l) {
                inRange = inRange && v >= 0 && v <= 1;
            }
            check(inRange, std::string(preset.name) + " " + std::string(roleName(PaletteRole(r))) +
                               ": linear channels in 0..1");
            check(ochre::toByte(l[0]) == c.r && ochre::toByte(l[1]) == c.g && ochre::toByte(l[2]) == c.b,
                  std::string(preset.name) + " " + std::string(roleName(PaletteRole(r))) +
                      ": back to the same bytes");
        }
    }
    for (int b = 0; b <= 255; b++) {
        check(ochre::toByte(ochre::toLinear(b / 255.0)) == b, "byte " + std::to_string(b) + " round trip");
    }
    check(ochre::toByte(-1) == 0 && ochre::toByte(2) == 255, "out of range linear values are clamped");
    std::array<std::optional<Rgb8>, paletteRoleCount> colours{};
    colours[static_cast<std::size_t>(PaletteRole::Oxide)] = Rgb8{1, 2, 3};
    const ochre::LinearPalette p = ochre::resolvePalette(2, colours), preset = ochre::resolvePalette(2);
    for (std::size_t r = 0; r < paletteRoleCount; r++) {
        const bool own = PaletteRole(r) == PaletteRole::Oxide;
        check((p.roles[r] == preset.roles[r]) != own, "an override replaces its role and only it");
    }
    check(p[PaletteRole::Oxide] == ochre::linear(Rgb8{1, 2, 3}), "the override's colour");
    check(ochre::resolvePalette(5)[PaletteRole::Body] == ochre::resolvePalette(1)[PaletteRole::Body],
          "a palette index wraps around the presets");
}

// ---- the scene
void sceneLook(const Description& d) {
    scene::Options options;
    options.look.emplace();
    options.look->paletteId = 3;
    options.look->peel = 0.7;
    options.colours[0] = Rgb8{9, 8, 7};
    const scene::Scene s = scene::build(d, options);
    check(s.visual.version == ochreVisualVersion && s.visual.params.paletteId == 3 &&
              s.visual.params.peel == 0.7 && s.visual.params.compactness == d.visual.params.compactness,
          "the scene carries the look: what built it from the description, the colouring from the options");
    check(s.noiseSeed == visual::noiseSeed(d.source.seed) && !s.bedding.empty() &&
              s.colours[0] == Rgb8{9, 8, 7},
          "the scene carries the noise seed, the bedding and the colours");
    check(s.bedding.at(1200, 600).surface ==
              visual::Bedding(d.source.curves, d.visual.surfaceIds, s.noiseSeed).at(1200, 600).surface,
          "the bedding is that of the description's curves and identities");
    layout::Params p;
    p.width = 1200;
    p.height = 600;
    p.ground = 480;
    const scene::Scene legacy = scene::build(build(layout::generate({{{300, 200}, {900, 200}}}, p)), options);
    check(legacy.visual.version == legacyVisualVersion && legacy.bedding.empty() && !legacy.colours[0],
          "a Legacy scene carries no look");

    // a blind cavity shallower than a unit: no walls, no floor, its funnel only
    Description shallow = d;
    std::size_t blind = 0, floors = 0;
    for (Hole& h : shallow.parts.body.holes) {
        if (h.cavity && !h.through && blind++ == 0) {
            h.depth = 0.5;
        }
    }
    const scene::Scene a = scene::build(d), b = scene::build(shallow);
    std::size_t frontA = 0, frontB = 0;
    for (const scene::Prism& prism : a.prisms) {
        if (prism.kind == scene::KIND.BODY && prism.z == d.parts.body.z) {
            frontA += prism.front.size();
            for (const scene::Floor& f : prism.floors) {
                floors += f.cavity ? 1 : 0;
            }
        }
    }
    for (const scene::Prism& prism : b.prisms) {
        if (prism.kind == scene::KIND.BODY && prism.z == d.parts.body.z) {
            frontB += prism.front.size();
        }
    }
    check(blind > 0 && frontB + 1 == frontA, "a cavity under a unit deep is not cut");
    check(a.holes.size() == b.holes.size(), "it keeps its funnel");
    check(floors > 0, "the floors of the blind cavities name their class");
}

// ---- the masks against the palette
void paletteSwitches(const Description& d) {
    const std::array<std::uint32_t, 5> order{0, 1, 2, 3, 0};
    const TileRequest picture = request(600, 150, 600, 420, 1);
    std::vector<Image> pictures, pigment, exposure;
    for (const std::uint32_t id : order) {
        const PreparedScene prepared = prepare(sceneOf(d, id), nullptr);
        pictures.push_back(paintTile(prepared, picture));
        TileRequest masks = picture;
        masks.mode = Mode::Mask;
        pigment.push_back(paintTile(prepared, masks));
        masks.mask = MaskView::Exposure;
        exposure.push_back(paintTile(prepared, masks));
    }
    std::size_t covered = 0;
    for (std::size_t i = 3; i < pigment[0].rgba.size(); i += 4) {
        covered += pigment[0].rgba[i] == 255;
    }
    check(covered > 10000, "the masks cover the rock");
    bool same = true;
    for (std::size_t k = 1; k < order.size(); k++) {
        same = same && pigment[k].rgba == pigment[0].rgba && exposure[k].rgba == exposure[0].rgba;
    }
    check(same, "the masks are the same with the palettes 0, 1, 2, 3, 0");
    check(pictures.front().rgba == pictures.back().rgba,
          "palette 0 paints the same picture before and after");
    check(pictures[1].rgba != pictures[0].rgba && pictures[3].rgba != pictures[2].rgba,
          "another palette paints other colours");
    bool someLayer = false, somePaint = false;
    for (std::size_t i = 0; i < pigment[0].rgba.size(); i += 4) {
        somePaint = somePaint || pigment[0].rgba[i] > 128;
        someLayer = someLayer || exposure[0].rgba[i + 2] > 64;
    }
    check(somePaint && someLayer, "there is old paint and there are grooves along the layers");
}

// ---- threads
void threads(const Description& d) {
    const PreparedScene prepared = prepare(sceneOf(d, 1), nullptr);
    std::vector<TileRequest> tiles;
    for (int k = 0; k < 6; k++) {
        tiles.push_back(request(700 + 128 * k, 300 + 64 * (k % 3), 128, 128, 2));
    }
    std::vector<Image> serial;
    std::vector<Surface> serialSurface;
    {
        PaintContext context;
        for (const TileRequest& t : tiles) {
            serial.emplace_back();
            paintTile(prepared, t, context, serial.back());
            serialSurface.emplace_back();
            paintSurface(prepared, t, context, serialSurface.back());
        }
    }
    for (const unsigned count : {1u, 3u, 8u}) {
        std::vector<Image> images(tiles.size() * count);
        std::vector<Surface> surfaces(tiles.size() * count);
        {
            std::vector<std::jthread> pool;
            for (unsigned t = 0; t < count; t++) {
                pool.emplace_back([&, t] {
                    PaintContext context; // (each thread paints every tile, in another order)
                    for (std::size_t i = 0; i < tiles.size(); i++) {
                        const std::size_t k = (i + t) % tiles.size();
                        paintTile(prepared, tiles[k], context, images[t * tiles.size() + k]);
                        paintSurface(prepared, tiles[k], context, surfaces[t * tiles.size() + k]);
                    }
                });
            }
        }
        bool same = true;
        for (std::size_t i = 0; i < images.size(); i++) {
            const std::size_t k = i % tiles.size();
            same = same && images[i].rgba == serial[k].rgba &&
                   surfaces[i].geometry == serialSurface[k].geometry &&
                   surfaces[i].light == serialSurface[k].light &&
                   surfaces[i].material == serialSurface[k].material;
        }
        check(same, "the same tiles on " + std::to_string(count) + " threads");
    }
}

// ---- the seam of two pieces
Description piece(double width, const std::vector<layout::Curve>& curves, double leftM) {
    layout::Params p;
    p.seed = 9;
    p.width = width;
    p.height = 720;
    p.ground = 600;
    BuildOptions o;
    o.visual = VisualParamsV2{};
    o.worldOriginM = {leftM, -20};
    o.surfaceIds.assign(curves.size(), 77);
    return build(layout::generate(curves, p), o);
}
void seam() {
    // a mesa in a world of 40 m, plain ground in the next 40 m: the level's pieces (prkos/level)
    const Description mesa = piece(960, {{{120, 360}, {480, 340}, {840, 380}}}, 30);
    const Description ground = piece(960, {}, 70);
    const std::array<Placed, 1> one{{{&mesa, 0, 0}}};
    const std::array<Placed, 2> two{{{&mesa, 0, 0}, {&ground, 960, 0}}};
    const Description alone = merge(one, {960, 720, 600}), joined = merge(two, {1920, 720, 600});
    const PreparedScene a = prepare(sceneOf(alone), nullptr), b = prepare(sceneOf(joined), nullptr);
    // (a) away from the seam the masks of the joined terrain are those of the piece alone
    const double scale = 2;
    TileRequest masks = request(560, 300, 400, 320, scale, Mode::Mask);
    const Image left = paintTile(a, masks), both = paintTile(b, masks);
    std::size_t compared = 0, differing = 0;
    for (int y = 0; y < left.height; y++) {
        for (int x = 0; x < left.width - static_cast<int>(48 * scale); x++) { // more than 2 m from the seam
            const std::size_t i = (static_cast<std::size_t>(y) * left.width + x) * 4;
            if (left.rgba[i + 3] == 255 && both.rgba[i + 3] == 255) {
                compared++;
                differing +=
                    !std::equal(left.rgba.begin() + i, left.rgba.begin() + i + 4, both.rgba.begin() + i);
            }
        }
    }
    check(compared > 20000 && differing == 0,
          "the masks of the joined pieces are the piece's own: " + std::to_string(differing) + " of " +
              std::to_string(compared) + " differ");
    // (b) across the seam the pigment does not jump more than between any two neighbouring columns
    for (const MaskView view : {MaskView::Pigment, MaskView::Exposure}) {
        masks = request(960 - 160, 560, 320, 100, scale, Mode::Mask, view); // (the strip of ground plates)
        const Image m = paintTile(b, masks);
        const int seamX = static_cast<int>(160 * scale);
        double seamSum = 0, otherSum = 0;
        int seamCount = 0, otherCount = 0;
        for (int y = 0; y < m.height; y++) {
            for (int x = 0; x + 1 < m.width; x++) {
                const std::size_t i = (static_cast<std::size_t>(y) * m.width + x) * 4;
                if (m.rgba[i + 3] != 255 || m.rgba[i + 7] != 255) {
                    continue;
                }
                double jump = 0;
                for (int c = 0; c < 3; c++) {
                    jump += std::abs(m.rgba[i + c] - m.rgba[i + 4 + c]);
                }
                if (x + 1 == seamX) {
                    seamSum += jump;
                    seamCount++;
                } else {
                    otherSum += jump;
                    otherCount++;
                }
            }
        }
        const double seamMean = seamSum / std::max(1, seamCount),
                     otherMean = otherSum / std::max(1, otherCount);
        check(seamCount > 50 && seamMean <= 2 * otherMean + 1,
              "no jump of the masks at the seam: " + std::to_string(seamMean) + " against " +
                  std::to_string(otherMean));
    }
}

// ---- the blind cavities
// Even-odd test of a point against one ring.
bool insideRing(const Ring& ring, double x, double y) {
    bool in = false;
    const std::size_t n = ring.size() / 2;
    for (std::size_t i = 0, j = n - 1; i < n; j = i++) {
        const double xi = ring[2 * i], yi = ring[2 * i + 1], xj = ring[2 * j], yj = ring[2 * j + 1];
        if ((yi > y) != (yj > y) && x < (xj - xi) * (y - yi) / (yj - yi) + xi) {
            in = !in;
        }
    }
    return in;
}
// Distance of a point to the edges of a ring.
double toOutline(const Ring& ring, double x, double y) {
    double best = 1e300;
    const std::size_t n = ring.size();
    for (std::size_t i = 0; i < n; i += 2) {
        const std::size_t j = (i + 2) % n;
        const double ax = ring[i], ay = ring[i + 1], dx = ring[j] - ax, dy = ring[j + 1] - ay;
        const double l = dx * dx + dy * dy,
                     t = l > 0 ? std::clamp(((x - ax) * dx + (y - ay) * dy) / l, 0.0, 1.0) : 0;
        best = std::min(best, std::hypot(x - ax - t * dx, y - ay - t * dy));
    }
    return best;
}
void cavities(const Description& d) {
    scene::Options options;
    options.holeDepth->haze = 1; // the tunnels fade away with their depth: blind cavities must not
    const PreparedScene prepared = prepare(scene::build(d, options), nullptr);
    const double scale = 2;
    std::size_t blind = 0, blindPixels = 0, blindOpen = 0, throughPixels = 0, throughOpen = 0;
    for (const Hole& h : d.parts.body.holes) {
        if (!h.cavity || (blind >= 12 && h.through)) {
            continue;
        }
        const std::array<double, 4> box = core::ringBBox(h.ring);
        const Image tile = paintTile(prepared, request(std::floor(box[0]), std::floor(box[1]),
                                                       std::ceil(box[2] - std::floor(box[0])) + 1,
                                                       std::ceil(box[3] - std::floor(box[1])) + 1, scale));
        for (int y = 0; y < tile.height; y++) {
            for (int x = 0; x < tile.width; x++) {
                const double wx = std::floor(box[0]) + (x + 0.5) / scale,
                             wy = std::floor(box[1]) + (y + 0.5) / scale;
                if (!insideRing(h.ring, wx, wy) || toOutline(h.ring, wx, wy) < 2) {
                    continue;
                }
                const bool open = tile.rgba[(static_cast<std::size_t>(y) * tile.width + x) * 4 + 3] < 255;
                if (h.through) {
                    throughPixels++;
                    throughOpen += open;
                } else {
                    blindPixels++;
                    blindOpen += open;
                }
            }
        }
        blind += h.through ? 0 : 1;
    }
    check(blind > 0 && blindPixels > 1000, "blind cavities were painted: " + std::to_string(blind));
    check(blindOpen == 0, "a blind cavity is opaque: " + std::to_string(blindOpen) + " of " +
                              std::to_string(blindPixels) + " pixels show what is behind");
    check(throughPixels > 0 && throughOpen * 2 > throughPixels, "a see-through opening shows what is behind");
}

// ---- the surface, lit again
std::array<double, 3> relight(const Surface& surface, const Shading& k, std::size_t i) {
    const std::uint16_t* g = surface.geometry.data() + i * 4;
    const std::uint8_t *l = surface.light.data() + i * 4, *m = surface.material.data() + i * 4;
    const double ou = g[0] / 32767.5 - 1, ov = g[1] / 32767.5 - 1, oz = 1 - std::abs(ou) - std::abs(ov);
    const double fold = std::max(-oz, 0.0), ox = ou + (ou >= 0 ? -fold : fold),
                 oy = ov + (ov >= 0 ? -fold : fold);
    const double length = std::sqrt(ox * ox + oy * oy + oz * oz);
    const double nx = ox / length, ny = oy / length, nz = oz / length;
    const double factor = g[3] / 16384.0, oc = l[0] / 255.0, s = l[1] / 255.0, hole = l[2] / 255.0;
    const auto [lx, ly, lz] = k.light;
    const double lxy = std::hypot(lx, ly) != 0 ? std::hypot(lx, ly) : 1;
    double dl = std::max(0.0, nx * lx + ny * ly + nz * lz);
    if (k.toonSteps != 0) {
        const double x = dl * k.toonSteps, f = std::floor(x),
                     t = std::clamp((x - f - 0.5 + k.toonSoft / 2) / k.toonSoft, 0.0, 1.0);
        dl = (f + t * t * (3 - 2 * t)) / k.toonSteps;
    }
    const double bv = ny > 0 ? k.bounce * ny * oc : 0;
    const double rv = k.skyRim * oc * std::max(0.0, -(nx * lx + ny * ly) / lxy) *
                      std::pow(std::max(0.0, 1 - nz), k.skyRimPower) * (m[3] / 255.0);
    const double up = 1 - k.holeUp + k.holeUp * std::max(0.0, -ny), hv = k.holeSky * hole * up;
    const double v0 = k.ambient * oc + k.diffuse * dl * (1 - k.shadow * s) * (0.6 + 0.4 * oc) + bv + rv + hv;
    const double iv = v0 > 1e-4 ? 1 / v0 : 0,
                 ss = (k.ambient * oc * k.sky + rv) * (1 - k.holeAmbient * hole) * iv;
    std::array<double, 3> out{};
    for (std::size_t c = 0; c < 3; c++) {
        double light = 1 + bv * iv * (k.bounceColour[c] - 1) + ss * (k.skyColour[c] - 1) +
                       hv * iv * (k.holeColour[c] - 1);
        light += (k.holeColour[c] - light) * std::min(1.0, k.holeCool * hole * up);
        out[c] = 255 * ochre::toSrgb(ochre::toLinear(m[c] / 255.0) * v0 * factor * light);
    }
    return out;
}
void surface(const Description& d) {
    const PreparedScene prepared = prepare(sceneOf(d, 2), nullptr);
    const Shading k = shading(prepared);
    check(k.ochre && !k.material, "the shading of an OchreV1 scene says so and has no material");
    TileRequest r = request(640, 160, 512, 384, 1);
    r.shadows = false;
    const Image picture = paintTile(prepared, r);
    Surface s;
    PaintContext context;
    paintSurface(prepared, r, context, s);
    std::size_t covered = 0, close = 0;
    double sum = 0, worst = 0;
    for (std::size_t i = 0; i < picture.rgba.size() / 4; i++) {
        if (picture.rgba[i * 4 + 3] < 255) {
            continue;
        }
        covered++;
        const std::array<double, 3> lit = relight(s, k, i);
        double off = 0;
        for (std::size_t c = 0; c < 3; c++) {
            off = std::max(off, std::abs(std::round(lit[c]) - picture.rgba[i * 4 + c]));
        }
        sum += off;
        worst = std::max(worst, off);
        close += off <= 3;
    }
    std::printf("surface lit again: %zu pixels, mean difference %.3f, largest %.0f\n", covered,
                sum / std::max<std::size_t>(1, covered), worst);
    check(covered > 10000 && sum / covered < 0.6 && close * 1000 >= covered * 995,
          "the surface lit again gives the picture");
}
// ---- the masks as surfaces, which the editor shows
void maskSurfaces(const Description& d) {
    const PreparedScene prepared = prepare(sceneOf(d), nullptr);
    PaintContext context;
    Surface s;
    for (int view = 0; view <= static_cast<int>(MaskView::Erosion); view++) {
        const TileRequest r = request(640, 160, 384, 384, 1, Mode::Mask, static_cast<MaskView>(view));
        const Image picture = paintTile(prepared, r);
        paintSurface(prepared, r, context, s);
        std::size_t covered = 0, same = 0;
        for (std::size_t i = 0; i < picture.rgba.size(); i += 4) {
            if (picture.rgba[i + 3] > 0) {
                covered++;
                same += std::equal(picture.rgba.begin() + i, picture.rgba.begin() + i + 3,
                                   s.material.begin() + i) &&
                        s.material[i + 3] == 255 && s.light[i + 3] == picture.rgba[i + 3];
            }
        }
        check(covered > 10000 && same == covered,
              "the surface of mask " + std::to_string(view) + " has the colours of its picture: " +
                  std::to_string(same) + " of " + std::to_string(covered));
    }
}

// ---- the camera's footprint
void footprint(const Description& d) {
    const PreparedScene prepared = prepare(sceneOf(d), nullptr);
    ochre::Detail before{0, 0, 0, 0};
    double least = 1, most = 0;
    for (const double pxPerMetre : {12., 24., 48., 96.}) { // what tiles are painted at for 16 to 80 on screen
        const ochre::Detail detail = ochre::detailAt(pxPerMetre);
        check(detail.fine >= before.fine && detail.groove >= before.groove && detail.plate >= before.plate &&
                  detail.erosion >= before.erosion,
              "no detail fades as the camera comes closer");
        before = detail;
        check(detail.plate == 1 && detail.erosion == 1, "the large details are whole at every one of them");
        const Image openings =
            paintTile(prepared, request(640, 160, 768, 512, pxPerMetre / 24, Mode::Mask, MaskView::Openings));
        std::size_t rock = 0, open = 0;
        for (std::size_t i = 0; i < openings.rgba.size(); i += 4) {
            if (openings.rgba[i + 3] == 255) {
                rock++;
                open += !std::equal(MASK_ROCK.begin(), MASK_ROCK.end(), openings.rgba.begin() + i);
            }
        }
        const double share = static_cast<double>(open) / static_cast<double>(std::max<std::size_t>(1, rock));
        least = std::min(least, share);
        most = std::max(most, share);
    }
    std::printf("openings cover %.2f to %.2f %% of the rock between 12 and 96 pixels per metre\n",
                100 * least, 100 * most);
    check(least > 0.01 && most - least < 0.01, "the openings are the same at every scale");
}
} // namespace

int main() {
    palettes();
    const Description d = ochreTerrain(3);
    check(d.visual.version == ochreVisualVersion, "the terrain has the OchreV1 look");
    sceneLook(d);
    paletteSwitches(d);
    threads(d);
    seam();
    cavities(ochreTerrain(4, 0.5));
    surface(d);
    maskSurfaces(d);
    footprint(d);
    if (failures > 0) {
        std::fprintf(stderr, "%d checks failed\n", failures);
        return 1;
    }
    std::puts("terrain ochre paint: ok");
    return 0;
}
