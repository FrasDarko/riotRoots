// Checks the rock's lighting on the GPU against the terrain painter. A tile painted as its surface and lit by
// the renderer (PainterlyRenderer::draw with a Backdrop) gives the picture paintTile() paints without cast
// shadows, to within the rounding of the surface, with the material, in Clay, in the OchreV1 look and as a
// mask of it (shown unlit; a Legacy rock has none and is painted in Clay). With the neighbours that cast
// shadows into it, the shadows the renderer casts lie where the painter's do. A building standing in front of
// the rock (Backdrop::buildings) shadows it, down and away from the sun, and its roof shadows its rear wall,
// as deeply as the rock's shadows, from the sun and from a lamp above it; the rock shadows it, and the rock
// it takes (Backdrop::cut) does not. It takes the shadows of the models, and the sky's light when a day
// passes; its colours are those prkos::buildings::pigmentShares() gives for the places its surface lies at,
// in every palette's and pattern's order, and its normals those of prkos::buildings::reliefAt(), from close
// up and over the coarser pixels of afar. The shadows kept from frame to frame are those cast anew after a
// building, or what buildings take of the rock, came, changed or went. Daylight
// (prkos/geometry/daylight.hpp) darkens a model where it lets in less light, changes nothing where it lets in
// all of it, and leaves the lamps' light. The lamp brightens the rock near it and leaves the rest as it was.
// A light strip lights as so many lamps along it would, near them and among many, and casts their shadows.
// The metal and the glass of a lamp cast into a building shadow nothing.
// Prints what the shadows cost in a 1920 x 1080 view, from afar and close up, also with four lamps and with
// buildings.
//
//     terrain_shading_tests <terrain fixtures> <terrain material folder> <staged assets>
//
// It needs an SDL GPU device (no window) and exits with 77, skipped, without one.
#include "prkos/procgen/buildings/extrusion.hpp"
#include "prkos/procgen/buildings/terrainCut.hpp"
#include "prkos/procgen/terrain/description.hpp"
#include "prkos/procgen/terrain/scene.hpp"
#include "prkos/procgen/terrainPaint/painter.hpp"
#include "prkos/render/buildingVertices.hpp"
#include "prkos/render/painterlyRenderer.hpp"
#include "render/src/gpuResources.hpp"

#include <SDL3/SDL.h>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iostream>
#include <optional>
#include <sstream>
#include <utility>

using namespace prkos;
using namespace prkos::paint;
namespace tp = prkos::terrain::paint;

namespace {
int failures = 0;
void fail(const std::string& what) {
    ++failures;
    std::cerr << "FAIL " << what << '\n';
}
std::string readText(const std::string& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        throw std::runtime_error("cannot read " + path);
    }
    std::ostringstream text;
    text << file.rdbuf();
    return text.str();
}

constexpr int SIZE = 256; ///< The tile and the view, in pixels.

/// A tile's surface on the device, with its constants.
struct Uploaded {
    Texture geometry, light, material;
    TerrainShading shading;
    /// The tile `column` and `row` tiles from the one draw() shows: 16 m square, one texel per pixel there.
    /// The buildings' front lies at `frontZ`.
    TerrainQuad quad(double column = 0, double row = 0, double frontZ = 0) const {
        return {geometry.get(),
                light.get(),
                material.get(),
                &shading,
                {16 * column, 16 * row},
                {16 * column + 16, 16 * row + 16},
                SIZE / 16.0,
                frontZ};
    }
};
Uploaded upload(SDL_GPUDevice* device, const tp::Surface& surface, const tp::PreparedScene& prepared,
                bool mask = false) {
    Uploaded tile;
    size_t bytes = 0;
    const auto w = static_cast<Uint32>(surface.width), h = static_cast<Uint32>(surface.height);
    tile.geometry = uploadPixels(device, surface.geometry.data(), w, h,
                                 SDL_GPU_TEXTUREFORMAT_R16G16B16A16_UNORM, 8, bytes);
    tile.light =
        uploadPixels(device, surface.light.data(), w, h, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 4, bytes);
    tile.material =
        uploadPixels(device, surface.material.data(), w, h, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 4, bytes);
    tile.shading = terrainShading(prepared, mask);
    return tile;
}

/// The target as it is: RGBA8, premultiplied.
std::vector<std::uint8_t> readBack(SDL_Renderer* renderer) {
    SDL_Surface* read = SDL_RenderReadPixels(renderer, nullptr);
    requireGpu(read != nullptr, "Read the target back");
    SDL_Surface* rgba = SDL_ConvertSurface(read, SDL_PIXELFORMAT_RGBA32);
    SDL_DestroySurface(read);
    requireGpu(rgba != nullptr, "Convert the read back pixels");
    std::vector<std::uint8_t> pixels(static_cast<size_t>(SIZE) * SIZE * 4);
    for (int y = 0; y < SIZE; y++) {
        std::copy_n(static_cast<const std::uint8_t*>(rgba->pixels) + static_cast<size_t>(y) * rgba->pitch,
                    SIZE * 4, pixels.data() + static_cast<size_t>(y) * SIZE * 4);
    }
    SDL_DestroySurface(rgba);
    return pixels;
}

using Buildings = std::shared_ptr<const std::vector<BuildingVertex>>;
/// The renderer drawing the tile at (0, 0) of `tiles` and `buildings` over transparent black, read back:
/// RGBA8, premultiplied.
std::vector<std::uint8_t> draw(PainterlyRenderer& painter, SDL_Renderer* renderer,
                               std::span<const TerrainQuad> tiles, const Appearance& look,
                               Buildings buildings = {}, std::shared_ptr<const buildings::CutField> cut = {},
                               std::shared_ptr<const geometry::Daylight> daylight = {},
                               std::span<const ModelInstance> models = {}) {
    const Viewport viewport{SIZE, SIZE, SIZE, SIZE};
    const Camera camera{{8, 8}, 1}; // 16 pixels per metre
    requireGpu(SDL_SetRenderDrawColor(renderer, 0, 0, 0, 0) && SDL_RenderClear(renderer), "Clear the target");
    painter.draw(camera, viewport, look, true,
                 Backdrop{.rock = tiles,
                          .daylight = std::move(daylight),
                          .cut = std::move(cut),
                          .buildings = std::move(buildings)},
                 models);
    return readBack(renderer);
}

// A wall is inserted, removed and reinserted while the camera moves. Require an actual
// reduction on the GPU path: two identical pictures with no omitted ranges prove little.
void occlusionPictures(PainterlyRenderer& painter, SDL_Renderer* renderer) {
    std::vector<BuildingVertex> mesh;
    auto triangle = [&](float x, float y, float width, float depth) {
        for (auto point : {WorldPoint{x, y}, WorldPoint{x + width, y}, WorldPoint{x, y + width}}) {
            mesh.push_back({float(point.x), float(point.y), depth, {0, 0, 127, 127}, {}});
        }
    };
    for (int i = 0; i < 128; ++i) {
        triangle(4, 4, .5f, 3);
    }
    const auto rear = std::make_shared<const std::vector<BuildingVertex>>(mesh);
    triangle(0, 0, 16, 1);
    const auto wall = std::make_shared<const std::vector<BuildingVertex>>(mesh);
    const Viewport viewport{SIZE, SIZE, SIZE, SIZE};
    for (int frame = 0; frame < 30; ++frame) {
        bool open = frame % 3 == 1;
        const Camera camera{{7.5 + frame / 30., 8}, 1};
        Backdrop level{.rock = {}, .buildings = open ? rear : wall};
        const auto picture = [&](Occlusion mode) {
            Appearance look;
            look.gridColumns = 96;
            look.occlusion = mode;
            requireGpu(SDL_SetRenderDrawColor(renderer, 0, 0, 0, 0) && SDL_RenderClear(renderer),
                       "Clear target");
            const auto stats = painter.draw(camera, viewport, look, true, level, {});
            if (mode == Occlusion::On &&
                (stats.occlusion.hidden != size_t(!open) || stats.buildings.picture != (open ? 128u : 1u))) {
                fail("wrong camera submission after a moving wall");
            }
            return readBack(renderer);
        };
        const auto reference = picture(Occlusion::Off);
        if (reference != picture(Occlusion::On) ||
            std::ranges::all_of(reference, [](auto x) { return x == 0; })) {
            fail("occlusion changed lit pixels");
        }
    }
    std::cout << "30 paired wall views, 20 real omissions, 10 reveals\n";
}
/// How many channels of two pictures differ, and by how much at most.
struct Apart {
    size_t channels = 0;
    int most = 0;
};
Apart between(const std::vector<std::uint8_t>& a, const std::vector<std::uint8_t>& b) {
    Apart apart;
    for (size_t i = 0; i < a.size(); ++i) {
        const int by = std::abs(int(a[i]) - int(b[i]));
        apart.channels += by > 0;
        apart.most = std::max(apart.most, by);
    }
    return apart;
}

/// The GPU's picture of a tile against the painter's, on the pixels the rock covers fully.
void compare(const std::string& what, const tp::Image& picture, const std::vector<std::uint8_t>& lit) {
    size_t covered = 0, close = 0;
    double sum = 0, worst = 0;
    for (size_t i = 0; i < lit.size(); i += 4) {
        if (picture.rgba[i + 3] < 255) {
            continue;
        }
        covered++;
        double off = 0;
        for (size_t c = 0; c < 3; c++) {
            off = std::max(off, std::abs(double(lit[i + c]) - picture.rgba[i + c]));
        }
        sum += off;
        worst = std::max(worst, off);
        close += off <= 3;
    }
    const double mean = sum / double(std::max<size_t>(1, covered)),
                 share = double(close) / double(std::max<size_t>(1, covered));
    std::cout << what << ": " << covered << " pixels, mean difference " << mean << ", largest " << worst
              << ", within 3: " << 100 * share << "%\n";
    if (covered < size_t(SIZE) * SIZE / 4) {
        fail(what + ": the tile shows too little rock to compare");
    }
    if (mean > .6 || share < .995) {
        fail(what + ": the GPU's picture differs from the painter's");
    }
}

double luma(const std::uint8_t* p) {
    return .299 * p[0] + .587 * p[1] + .114 * p[2];
}
/// Where the shadows the renderer casts (`shadowed` against `lit`, drawn without them) lie against those of
/// the painter (`picture` against `plain`): on the pixels the rock covers fully, the shared part of the two
/// shadows (intersection over union).
void compareShadows(const tp::Image& plain, const tp::Image& picture, const std::vector<std::uint8_t>& lit,
                    const std::vector<std::uint8_t>& shadowed) {
    size_t covered = 0, painted = 0, cast = 0, both = 0;
    for (size_t i = 0; i < lit.size(); i += 4) {
        if (picture.rgba[i + 3] < 255) {
            continue;
        }
        covered++;
        const bool p = luma(&plain.rgba[i]) - luma(&picture.rgba[i]) > 12,
                   c = luma(&lit[i]) - luma(&shadowed[i]) > 12;
        painted += p;
        cast += c;
        both += p && c;
    }
    const double shared = double(both) / double(std::max<size_t>(1, painted + cast - both));
    std::cout << "shadows: the painter's on " << 100.0 * double(painted) / double(covered)
              << "% of the rock, "
              << "the renderer's on " << 100.0 * double(cast) / double(covered) << "%, shared "
              << 100 * shared << "%\n";
    if (painted < covered / 50) {
        fail("the tile has too little shadow to compare");
    }
    if (shared < .8) {
        fail("the shadows the renderer casts are not where the painter's are");
    }
}

/// With the lamp over the rock, the rock near it is brighter, and beyond its reach unchanged (a surface it
/// lights is drawn at most its reach x (1 + rise) from it).
void checkLamp(const std::vector<std::uint8_t>& dark, const std::vector<std::uint8_t>& lit,
               const tp::Image& picture, const Lamp& lamp) {
    double near = 0, nearLit = 0;
    size_t changedFar = 0;
    for (int y = 0; y < SIZE; y++) {
        for (int x = 0; x < SIZE; x++) {
            const size_t i = (static_cast<size_t>(y) * SIZE + static_cast<size_t>(x)) * 4;
            if (picture.rgba[i + 3] < 255) {
                continue;
            }
            const double metres =
                std::hypot((x + .5) / 16 - lamp.position.x, (y + .5) / 16 - lamp.position.y);
            if (metres < 1) {
                near += luma(&dark[i]);
                nearLit += luma(&lit[i]);
            } else if (metres > lamp.reachM * (1 + Perspective{}.rise)) {
                changedFar +=
                    !std::equal(dark.begin() + long(i), dark.begin() + long(i) + 4, lit.begin() + long(i));
            }
        }
    }
    std::cout << "lamp: rock within 1 m " << (near > 0 ? nearLit / near : 0) << " times as bright\n";
    if (!(nearLit > near * 1.1)) {
        fail("the lamp does not brighten the rock near it");
    }
    if (changedFar != 0) {
        fail("the lamp changes " + std::to_string(changedFar) + " pixels beyond its reach");
    }
}
/// The mean of how much brighter `lit` is than `dark` over the pixels from `x0`, `y0` to `x1`, `y1`.
double brightening(const std::vector<std::uint8_t>& dark, const std::vector<std::uint8_t>& lit, int x0,
                   int y0, int x1, int y1) {
    double sum = 0;
    for (int y = y0; y < y1; y++) {
        for (int x = x0; x < x1; x++) {
            const size_t i = (static_cast<size_t>(y) * SIZE + static_cast<size_t>(x)) * 4;
            sum += luma(&lit[i]) - luma(&dark[i]);
        }
    }
    return sum / double((x1 - x0) * (y1 - y0));
}

/// A building under a lamp above it and in front of it, drawn with and without the shadows, each with and
/// without the lamp. The roof shadows the rear wall from the
/// lamp, so the lamp brightens the wall less with the shadows than without them; it lights the face running
/// back from the roof alike.
/// @param top The first of the three rows of pixels in the middle of the roof's top face.
void checkLampShadow(int top, const std::vector<std::uint8_t>& shadowedLamp,
                     const std::vector<std::uint8_t>& shadowed, const std::vector<std::uint8_t>& lamp,
                     const std::vector<std::uint8_t>& plain) {
    // 16 pixels per metre: from 4 to 6 m across, the rear wall from 2.75 to 5 m down
    const double wall = brightening(shadowed, shadowedLamp, 64, 44, 96, 80),
                 openWall = brightening(plain, lamp, 64, 44, 96, 80),
                 roof = brightening(shadowed, shadowedLamp, 64, top, 96, top + 3),
                 openRoof = brightening(plain, lamp, 64, top, 96, top + 3);
    std::cout << "lamp above a building: its rear wall " << wall << " brighter with the shadows, " << openWall
              << " without; its roof " << roof << " and " << openRoof << "\n";
    if (!(openWall > 4)) {
        fail("the lamp does not light the rear wall");
    } else if (!(wall < .4 * openWall)) {
        fail("the roof does not shadow the rear wall from the lamp");
    }
    if (!(roof > .7 * openRoof && openRoof > 4)) {
        fail("the lamp does not light the roof alike with and without the shadows");
    }
}

/// How far apart two pictures are.
struct PictureGap {
    double mean{};  ///< The mean difference of their colours, of 255.
    double share{}; ///< Of the colours, those that differ by more than 4.
    int most{};     ///< The greatest difference.
};
PictureGap apart(const std::vector<std::uint8_t>& a, const std::vector<std::uint8_t>& b) {
    double sum = 0, many = 0;
    int most = 0;
    for (size_t i = 0; i < a.size(); ++i) {
        const int d = std::abs(int(a[i]) - int(b[i]));
        sum += d;
        many += d > 4;
        most = std::max(most, d);
    }
    return {sum / double(a.size()), many / double(a.size()), most};
}
/// `strip` as so many lamps along it, each with its share of the strength.
std::vector<Lamp> asPoints(const Lamp& strip, int count) {
    std::vector<Lamp> points(size_t(count), strip);
    for (int i = 0; i < count; ++i) {
        points[size_t(i)].position.x += ((i + .5) / count - .5) * strip.stripLengthM;
        points[size_t(i)].strength /= float(count);
        points[size_t(i)].stripLengthM = 0;
    }
    return points;
}
/// `lamp` after so many others, which light nothing, that none of the channels is left for it.
std::vector<Lamp> listed(const Lamp& lamp) {
    Lamp first;
    first.position = lamp.position;
    first.reachM = 1e-3f;
    first.strength = 1e6f;
    std::vector<Lamp> lamps(maxLamps, first);
    lamps.push_back(lamp);
    return lamps;
}
/// A lamp in a room (`shown` draws it lit by some lamps), drawn at pixel `x`, `y` with the rear wall behind
/// it: hung close to that wall it lights a smaller part of it, and that more brightly; as a cone it lights
/// only what it is turned to; and all this whether it has a shadow channel or is one of many in the lists by
/// tile.
template <class Shown> void checkHung(const Lamp& lamp, int x, int y, const Shown& shown) {
    Lamp near = lamp, into = lamp, away = lamp;
    near.depthM = 1.5;
    into.apertureRad = away.apertureRad = 1.f;
    into.direction = {0, 0, -1};
    away.direction = {0, 0, 1};
    const auto dark = shown({}, false), plane = shown({lamp}, false), wall = shown({near}, false),
               cone = shown({into}, false), turned = shown({away}, false);
    const auto middle = [&](const auto& lit) { return brightening(dark, lit, x - 4, y - 4, x + 4, y + 4); };
    const auto aside = [&](const auto& lit) { return brightening(dark, lit, x - 36, y, x - 28, y + 8); };
    int most = 0;
    for (const Lamp& one : {near, into}) {
        most = std::max(most, apart(shown({one}, false), shown(listed(one), false)).most);
    }
    std::cout << "lamp in a room: behind it " << middle(plane) << " brighter and aside " << aside(plane)
              << "; hung close to the wall " << middle(wall) << " and " << aside(wall) << "; as a cone "
              << middle(cone) << " and " << aside(cone) << ", turned away " << middle(turned)
              << "; in the lists at most " << most << " different\n";
    if (!(middle(wall) > 1.2 * middle(plane) && aside(wall) < .8 * aside(plane))) {
        fail("a lamp hung close to the rear wall does not light it from there");
    }
    if (!(middle(cone) > .9 * middle(plane) && aside(cone) < .1 * aside(plane) && middle(turned) < 1)) {
        fail("a cone does not light what it is turned to, and that alone");
    }
    if (most > 1) {
        fail("a lamp hung in the depth, or a cone, lights differently among many lamps");
    }
}
/// A light strip in a scene (`shown` draws it lit by some lamps, with their shadows or without) lights it as
/// the lamps it can be taken apart into, whether it has a shadow channel or is one of many in the lists by
/// tile, and nearer to their shadows than a lamp in its middle does; no longer than a hair, it is that lamp.
template <class Shown> void checkStrip(const Lamp& strip, const Shown& shown) {
    Lamp middle = strip, hair = strip;
    middle.stripLengthM = 0;
    hair.stripLengthM = 1e-3;
    const auto open = shown({strip}, false), points = shown(asPoints(strip, 48), false);
    const auto lit = apart(open, points), far = apart(shown({middle}, false), points),
               tiled = apart(open, shown(listed(strip), false)),
               one = apart(shown({hair}, true), shown({middle}, true));
    const auto four = shown(asPoints(strip, 4), true);
    const auto cast = apart(shown({strip}, true), four), point = apart(shown({middle}, true), four);
    std::cout << "light strip: " << lit.mean << " from 48 lamps (" << 100 * lit.share
              << "% by over 4, at most " << lit.most << "), a lamp " << far.mean << "; in the lists at most "
              << tiled.most << "; its shadows " << cast.mean << " from those of 4 lamps, a lamp's "
              << point.mean << "; a hair of it " << one.mean << " from a lamp (" << 100 * one.share
              << "% by over 4)\n";
    // A face whose plane parts the strip takes a little less than its points in front of it send: a few
    // pixels.
    if (!(far.mean > .2 && lit.mean < .1 * far.mean && lit.share < 1e-3)) {
        fail("a light strip does not light as the lamps along it");
    }
    if (tiled.most > 1) {
        fail("a light strip lights differently among many lamps");
    }
    if (!(cast.mean < .5 * point.mean)) {
        fail("a light strip does not cast the shadows of the lamps along it");
    }
    if (one.share > 1e-4) { // where the edge of a shadow lies between two texels
        fail("a light strip of no length is not a lamp");
    }
}

/// A building set into the rock, over all of the view, drawn with the rock round it and what it takes of that
/// rock (`set`), and with the rock it takes not there at all (`without`): what it takes does not shadow it,
/// so the two are the same. With the rock there and nothing taken of it (`buried`), the picture is another.
void checkTakenRock(const std::vector<std::uint8_t>& set, const std::vector<std::uint8_t>& without,
                    const std::vector<std::uint8_t>& buried) {
    const auto differing = [&set](const std::vector<std::uint8_t>& other) {
        size_t differ = 0;
        for (size_t i = 0; i < set.size(); i += 4) {
            bool apart = false;
            for (size_t c = 0; c < 4; c++) {
                apart = apart || std::abs(int(set[i + c]) - int(other[i + c])) > 2;
            }
            differ += apart;
        }
        return differ;
    };
    const size_t pixels = set.size() / 4, gone = differing(without), kept = differing(buried);
    std::cout << "building set into the rock: " << gone << " of " << pixels
              << " pixels change without the rock it takes, " << kept << " when it takes none\n";
    if (gone > pixels / 1000) {
        fail("the rock a building takes still shadows it");
    }
    if (kept < pixels / 10) {
        fail("the rock in front of a building does not cover or shadow it");
    }
}

/// Daylight over the view (8 m around its centre): all of it, but `sky`, `sun` and `day` in the box.
std::shared_ptr<const geometry::Daylight> daylightOver(Bounds box, double sky, double sun, double day = 1) {
    auto d = std::make_shared<geometry::Daylight>();
    d->corner = {-8, -8};
    d->cell = .25;
    d->width = d->height = 129;
    d->light.assign(size_t(d->width) * d->height * 4, 255);
    for (int j = 0; j < d->height; j++) {
        for (int i = 0; i < d->width; i++) {
            const double x = d->corner.x + i * d->cell, y = d->corner.y + j * d->cell;
            if (x >= box.left && x <= box.right && y >= box.top && y <= box.bottom) {
                const size_t k = (size_t(j) * d->width + i) * 4;
                d->light[k] = std::uint8_t(std::lround(sky * 255));
                d->light[k + 1] = std::uint8_t(std::lround(sun * 255));
                d->light[k + 2] = std::uint8_t(std::lround(day * 255));
            }
        }
    }
    return d;
}
/// A model in a building, drawn without daylight (`plain`), with all of it everywhere (`full`), dark where it
/// stands (`dark`) and so with a lamp beside it (`lamp`); `empty` is the building without it. All of the
/// light changes nothing, a dark place darkens the model and nothing else, and the lamp still lights it
/// there.
void checkDaylight(const std::vector<std::uint8_t>& empty, const std::vector<std::uint8_t>& plain,
                   const std::vector<std::uint8_t>& full, const std::vector<std::uint8_t>& dark,
                   const std::vector<std::uint8_t>& lamp) {
    size_t differ = 0, model = 0, elsewhere = 0;
    double open = 0, shut = 0, lamped = 0;
    for (size_t i = 0; i < plain.size(); i += 4) {
        bool drawn = false, changed = false;
        for (size_t c = 0; c < 4; c++) {
            differ += std::abs(int(plain[i + c]) - int(full[i + c])) > 1;
            drawn = drawn || std::abs(int(plain[i + c]) - int(empty[i + c])) > 2;
            changed = changed || std::abs(int(plain[i + c]) - int(dark[i + c])) > 2;
        }
        if (changed) {
            model++;
            open += luma(&plain[i]);
            shut += luma(&dark[i]);
            lamped += luma(&lamp[i]);
            elsewhere += !drawn;
        }
    }
    const double pixels = double(std::max<size_t>(1, model));
    std::cout << "daylight: " << differ << " channels change with all of it; a model " << open / pixels
              << " bright, in the dark " << shut / pixels << " (" << model << " pixels, " << elsewhere
              << " beside it), with a lamp there " << lamped / pixels << "\n";
    if (differ > 0) {
        fail("all of the daylight changes the picture");
    }
    if (model < 200 || !(shut < .75 * open)) {
        fail("a dark place does not darken a model");
    }
    if (elsewhere > model / 10) {
        fail("a model's daylight changes what is round it");
    }
    if (!(lamped > shut + 10 * pixels)) {
        fail("a lamp does not light a model in the dark");
    }
}

/// The median of `values`, 1 when there are none.
double median(std::vector<double> values) {
    if (values.empty()) {
        return 1;
    }
    std::ranges::nth_element(values, values.begin() + std::ptrdiff_t(values.size() / 2));
    return values[values.size() / 2];
}

/// `rooms` cast as buildings to be set into the rock, lit by the default view's sun.
Buildings cast(std::span<const buildings::Room> rooms) {
    const buildings::Style style;
    const Perspective view;
    return std::make_shared<const std::vector<BuildingVertex>>(
        buildingVertices(buildings::extrude(buildings::generate(rooms, style), style, view)));
}
/// Those buildings with a bar of `stuff` across the middle of a room, between the viewer and the rear wall.
Buildings barred(std::span<const buildings::Room> rooms, buildings::Stuff stuff) {
    const buildings::Style style;
    auto mesh = buildings::extrude(buildings::generate(rooms, style), style, Perspective{});
    for (const auto& [x, y] :
         {std::pair{3.5f, 3.9f}, {6.5f, 3.9f}, {6.5f, 4.2f}, {3.5f, 3.9f}, {6.5f, 4.2f}, {3.5f, 4.2f}}) {
        mesh.vertices.push_back({.x = x, .y = y, .depth = 1, .normal = {0, 0, 1}, .stuff = stuff});
    }
    return std::make_shared<const std::vector<BuildingVertex>>(buildingVertices(mesh));
}
/// A lamp's metal and glass in a building shadow nothing (`shown` draws the building with a bar of a stuff
/// in it, or without one, with the shadows or not): beside the bar the picture is the one without it. A bar
/// of the building's own material does cast a shadow there.
template <class Shown> void checkFittingShadow(const std::string& light, const Shown& shown) {
    const auto open = shown({}, false), shadowed = shown({}, true);
    const auto beside = [&](buildings::Stuff stuff) {
        const auto bar = shown(stuff, false), cast = shown(stuff, true);
        int changed = 0;
        for (size_t i = 0; i < open.size(); i += 4) {
            changed += std::equal(&open[i], &open[i] + 4, &bar[i]) &&
                       !std::equal(&shadowed[i], &shadowed[i] + 4, &cast[i]);
        }
        return changed;
    };
    const int own = beside(buildings::Stuff::Cast), metal = beside(buildings::Stuff::Metal),
              glass = beside(buildings::Stuff::Glass);
    std::cout << "a bar in a building, " << light << ": its shadow changes " << own
              << " pixels, a lamp's metal " << metal << ", its glass " << glass << "\n";
    if (own < 200) {
        fail("a bar in a building casts no shadow from " + light);
    }
    if (metal != 0 || glass != 0) {
        fail("a lamp cast into a building shadows it from " + light);
    }
}
/// What those buildings take of the rock.
std::shared_ptr<const buildings::CutField> takenBy(std::span<const buildings::Room> rooms) {
    const buildings::Style style;
    return std::make_shared<const buildings::CutField>(
        buildings::cutField(buildings::generate(rooms, style), style));
}

/// A surface of the buildings across 16 x 16 m that slants back through the material.
struct SlantingSurface {
    buildings::Mesh mesh;
    Buildings shown;
    SlantingSurface() {
        mesh.rise = Perspective{}.rise;
        for (const auto& [x, y] :
             {std::pair{0., 0.}, {16., 0.}, {16., 16.}, {0., 0.}, {16., 16.}, {0., 16.}}) {
            mesh.vertices.push_back(vertex(x, y));
        }
        shown = std::make_shared<const std::vector<BuildingVertex>>(buildingVertices(mesh));
    }
    static buildings::MeshVertex vertex(double x, double y) {
        return {float(x), float(y), float(.3 + .22 * x + .11 * y), {0, 0, 1}, buildings::Face::Front};
    }
    /// Where in the material the place drawn at (x, y) lies.
    std::array<float, 3> at(double x, double y) const {
        return buildings::materialPosition(mesh, vertex(x, y));
    }
    std::vector<std::uint8_t> draw(PainterlyRenderer& painter, SDL_Renderer* renderer, const Appearance& look,
                                   const buildings::Material& made, const Camera& camera) const {
        requireGpu(SDL_SetRenderDrawColor(renderer, 0, 0, 0, 0) && SDL_RenderClear(renderer),
                   "Clear the target");
        painter.draw(camera, {SIZE, SIZE, SIZE, SIZE}, look, true,
                     Backdrop{.rock = {}, .buildings = shown, .buildingMaterial = made});
        return readBack(renderer);
    }
};

/// The shader's pigment (buildingMaterial.glsl) against its definition: a surface across the whole view that
/// slants back through the material, unlit, each pixel against the colour of the pigment that
/// buildings::pigmentShares() says lies there. Pixels on or next to an edge between two pigments are left
/// out (the shader widens those to a pixel), and a tone as strong as the tile may have is allowed for. And
/// the same surface lit: without relief and shadows the light is even.
void checkPigment(PainterlyRenderer& painter, SDL_Renderer* renderer, const buildings::Material& material) {
    const SlantingSurface surface;
    Appearance unlit;
    unlit.view = View::Albedo;
    unlit.shadows = false;
    const auto show = [&](const Appearance& look, const buildings::Material& made, const Camera& camera) {
        return surface.draw(painter, renderer, look, made, camera);
    };
    const auto picture = show(unlit, material, {{8, 8}, 1});

    std::vector<std::array<float, buildings::pigmentCount>> shares;
    for (int j = 0; j < SIZE; j++) {
        for (int i = 0; i < SIZE; i++) {
            shares.push_back(buildings::pigmentShares(material, surface.at((i + .5) / 16, (j + .5) / 16)));
        }
    }
    const auto pigment = [&](int i, int j) {
        const auto& s = shares[size_t(j) * SIZE + size_t(i)];
        const auto most = std::ranges::max_element(s);
        return *most > .99f ? int(most - s.begin()) : -1;
    };
    int compared = 0, right = 0;
    std::array<bool, buildings::pigmentCount> seen{};
    for (int j = 1; j + 1 < SIZE; j++) {
        for (int i = 1; i + 1 < SIZE; i++) {
            const int k = pigment(i, j);
            bool inside = k >= 0;
            for (const auto& [di, dj] : {std::pair{-1, 0}, {1, 0}, {0, -1}, {0, 1}}) {
                inside = inside && pigment(i + di, j + dj) == k;
            }
            if (!inside) {
                continue;
            }
            seen[size_t(k)] = true;
            compared++;
            const auto& colour = buildings::palettes[material.palette].colours[size_t(k)];
            const auto* p = &picture[(size_t(j) * SIZE + size_t(i)) * 4];
            bool same = true;
            for (size_t c = 0; c < 3; c++) {
                same = same && std::abs(double(p[c]) - colour[c]) <= 2 + .03 * colour[c];
            }
            right += same;
        }
    }
    const double share = double(right) / std::max(1, compared);
    const auto name = std::string(buildings::palettes[material.palette].id);
    // Lit, without relief, the surface takes the same light all over: no pixel may lose it. From close up,
    // where neighbouring pixels read the same from the maps.
    buildings::Material level = material;
    level.relief = 0;
    Appearance sunny = unlit;
    sunny.view = View::Lit;
    const auto brightness = [](const std::vector<std::uint8_t>& from, size_t i) {
        return luma(&from[i * 4]) / 255;
    };
    size_t unevenly = 0;
    for (const WorldPoint centre : {WorldPoint{2, 2}, {6, 11}, {11, 5}, {14, 13}}) {
        const Camera close{centre, 16};
        const auto albedo = show(unlit, level, close), lit = show(sunny, level, close);
        std::vector<double> lights;
        for (size_t i = 0; i < size_t(SIZE) * SIZE; i++) {
            lights.push_back(brightness(lit, i) / brightness(albedo, i));
        }
        const double light = median(lights);
        unevenly +=
            size_t(std::ranges::count_if(lights, [&](double v) { return std::abs(v - light) > .03; }));
    }
    if (unevenly) {
        fail("the material of " + name + " loses the light on " + std::to_string(unevenly) + " pixels");
    }
    // The look's relief (Foundry's key H) is the material's too: off, the surface is the one without relief.
    const Camera near{{6, 11}, 16};
    for (const View view : {View::Lit, View::Normal}) {
        Appearance shown = unlit;
        shown.view = view;
        const auto rough = show(shown, material, near);
        shown.relief = 0;
        if (show(shown, material, near) != show(shown, level, near)) {
            fail("the look's relief leaves some of the relief of " + name);
        }
        if (show(shown, material, near) == rough) {
            fail("the look's relief does not change " + name);
        }
    }
    std::cout << "pigment, " << name << ": " << compared << " pixels away from the edges, " << 100 * share
              << "% in their colour\n";
    if (compared < SIZE * SIZE / 2 || std::ranges::count(seen, true) < 3) {
        fail("the pigment of " + name + ": too little of it to compare");
    }
    if (share < .998) {
        fail("the pigment of " + name + " is not drawn where its definition has it");
    }
}

/// The shader's relief of the skin (buildingSkin.frag) against its definition: the same surface's normals,
/// less those the tile alone gives, each pixel against the slope buildings::reliefAt() has over that pixel.
/// And the slopes the renderer keeps while the view moves are those it works out anew.
void checkRelief(PainterlyRenderer& painter, SDL_Renderer* renderer, buildings::Material material) {
    material.wear = 0;
    material.relief = 2; // the pictures have steps of a 127th
    buildings::Material plain = material;
    plain.cellReliefM = plain.crackleStrength = 0;
    const SlantingSurface surface;
    Appearance normals;
    normals.view = View::Normal;
    normals.shadows = false;
    for (const double zoom : {16., 4., 1.}) {
        const double perPixel = 1 / (16 * zoom);
        const WorldPoint centre = zoom > 1 ? WorldPoint{6.25, 10.75} : WorldPoint{8, 8};
        const auto rough = surface.draw(painter, renderer, normals, material, {centre, zoom}),
                   level = surface.draw(painter, renderer, normals, plain, {centre, zoom});
        const auto origin = surface.at(0, 0), right = surface.at(1, 0), below = surface.at(0, 1);
        buildings::PixelOnSurface pixel;
        for (size_t k = 0; k < 3; k++) {
            pixel.across[k] = float((right[k] - origin[k]) * perPixel);
            pixel.down[k] = float((below[k] - origin[k]) * perPixel);
        }
        // the slopes along x and y that give a normal of the picture
        const auto slopeAt = [](const std::uint8_t* p) {
            const double z = p[2] / 127.5 - 1;
            return std::array{-(p[0] / 127.5 - 1) / z, (p[1] / 127.5 - 1) / z};
        };
        size_t alike = 0, steep = 0;
        for (int j = 0; j < SIZE; j++) {
            for (int i = 0; i < SIZE; i++) {
                const auto there = surface.at(centre.x + (i + .5 - SIZE / 2) * perPixel,
                                              centre.y + (j + .5 - SIZE / 2) * perPixel);
                const auto slope = buildings::reliefAt(material, there, pixel).slope;
                const double steepness = std::hypot(slope[0], slope[1]);
                const double held = std::min(1., buildings::reliefField.steepest / std::max(steepness, 1e-9));
                const size_t at = (size_t(j) * SIZE + size_t(i)) * 4;
                const auto a = slopeAt(&rough[at]), b = slopeAt(&level[at]);
                alike += std::hypot((a[0] - b[0]) / material.relief - held * slope[0],
                                    (a[1] - b[1]) / material.relief - held * slope[1]) < .012;
                steep += steepness > .03;
            }
        }
        const double all = double(SIZE) * SIZE, share = double(alike) / all;
        std::cout << "relief at " << 1 / perPixel << " px per metre, pattern " << material.seed << ": "
                  << 100 * share << "% of the pixels as defined, " << 100 * double(steep) / all
                  << "% steeper than 0.03\n";
        if (share < .995) {
            fail("the relief of the buildings is not drawn as defined");
        }
        if (zoom > 1 && double(steep) / all < .03) {
            fail("too little relief of the buildings to compare");
        }
    }
    // Over the kept texels and past where they repeat, in both directions and back.
    buildings::Material other = material;
    other.seed++;
    const auto at = [&](const buildings::Material& made, const WorldPoint& centre) {
        return surface.draw(painter, renderer, normals, made, {centre, 4});
    };
    at(other, {3, 3});
    for (const WorldPoint centre : {WorldPoint{3, 3},
                                    {4.3, 3.2},
                                    {5.5, 4.9},
                                    {7.1, 7.2},
                                    {10, 8},
                                    {12.7, 11},
                                    {11.9, 12.6},
                                    {10.2, 9.4}}) {
        const auto kept = at(material, centre);
        if (centre.x == 5.5 || centre.x == 12.7 || centre.x == 10.2) {
            at(other, centre);
            if (at(material, centre) != kept) {
                fail("the relief kept while the view moved is not the one worked out anew");
            }
        }
    }
}

/// What a building taking `box` of the rock, `depthM` deep, would: four texels per metre.
std::shared_ptr<const buildings::CutField> cutOut(const Bounds& box, double depthM) {
    auto field = std::make_shared<buildings::CutField>();
    field->origin = {box.left - 1, box.top - 1};
    field->perMetre = 4;
    field->width = int((box.right - box.left + 2) * 4) + 1;
    field->height = int((box.bottom - box.top + 2) * 4) + 1;
    field->bandM = 1;
    for (int j = 0; j < field->height; j++) {
        for (int i = 0; i < field->width; i++) {
            const double x = field->origin.x + i / 4., y = field->origin.y + j / 4.;
            const double outside = std::max({box.left - x, x - box.right, box.top - y, y - box.bottom});
            field->distance.push_back(float(std::clamp(outside, -1., 1.)));
            field->envelope.push_back(field->distance.back());
            field->depth.push_back(outside < 0 ? float(depthM) : 0.f);
        }
    }
    return field;
}

/// An upright post of `width` x `height` metres round its origin, of one joint.
model::Model post(float width, float height) {
    model::Model made;
    made.name = "post";
    made.joints = {{"root", -1, {}, {}}};
    for (int axis = 0; axis < 3; axis++) {
        for (const float side : {-1.f, 1.f}) {
            const auto first = std::uint32_t(made.vertices.size());
            for (const auto& [u, v] : {std::pair{-1.f, -1.f}, {1.f, -1.f}, {1.f, 1.f}, {-1.f, 1.f}}) {
                std::array<float, 3> at{}, normal{};
                at[size_t(axis)] = normal[size_t(axis)] = side;
                at[size_t(axis + 1) % 3] = side * u; // counter-clockwise from outside
                at[size_t(axis + 2) % 3] = v;
                model::Vertex vertex;
                vertex.position = {at[0] * width / 2, at[1] * height / 2, at[2] * width / 2};
                vertex.normal = normal;
                made.vertices.push_back(vertex);
            }
            for (const std::uint32_t corner : {0, 1, 2, 0, 2, 3}) {
                made.indices.push_back(first + corner);
            }
        }
    }
    made.parts = {{"post", 0, std::uint32_t(made.indices.size()), -1}};
    model::measure(made);
    return made;
}

/// A building without a model in front of it and with it, with the shadows and without them (which tells
/// where the model itself is drawn): the model shadows the building beside itself, and lights it nowhere.
void checkModelOnBuilding(const std::string& light, const std::vector<std::uint8_t>& alone,
                          const std::vector<std::uint8_t>& with, const std::vector<std::uint8_t>& openAlone,
                          const std::vector<std::uint8_t>& openWith, const Bounds& buildingPx) {
    size_t covered = 0, darker = 0, lighter = 0;
    for (int y = int(buildingPx.top); y < int(buildingPx.bottom); y++) {
        for (int x = int(buildingPx.left); x < int(buildingPx.right); x++) {
            const size_t i = (size_t(y) * SIZE + size_t(x)) * 4;
            if (!std::equal(&openAlone[i], &openAlone[i] + 4, &openWith[i])) {
                covered++;
                continue;
            }
            darker += luma(&alone[i]) - luma(&with[i]) > 12;
            lighter += luma(&with[i]) - luma(&alone[i]) > 4;
        }
    }
    std::cout << "a model in a building, " << light << ": drawn over " << covered << " pixels, its shadow on "
              << darker << " beside them\n";
    if (!covered) {
        fail("the model in a building is not drawn (" + light + ")");
    } else if (darker < covered / 4) {
        fail("a model casts no shadow on a building (" + light + ")");
    } else if (lighter) {
        fail("a model lights a building (" + light + ")");
    }
}

/// The inside of a building in the level's own light (`own`), in the same light given as the sky's (`same`),
/// and at night with no sun or moon (`night`: `ambient` of the level's, bluish): the same picture, then as
/// much darker as the ambient light is, and bluer.
void checkSky(const std::vector<std::uint8_t>& own, const std::vector<std::uint8_t>& same,
              const std::vector<std::uint8_t>& night, double ambient, const Bounds& insidePx) {
    size_t pixels = 0, apart = 0;
    std::vector<double> left, bluer;
    for (int y = int(insidePx.top); y < int(insidePx.bottom); y++) {
        for (int x = int(insidePx.left); x < int(insidePx.right); x++) {
            const size_t i = (size_t(y) * SIZE + size_t(x)) * 4;
            pixels++;
            int most = 0;
            for (size_t c = 0; c < 3; c++) {
                most = std::max(most, std::abs(int(own[i + c]) - int(same[i + c])));
            }
            apart += most > 3;
            left.push_back(luma(&night[i]) / std::max(luma(&own[i]), 1.));
            bluer.push_back((double(night[i + 2]) / std::max<double>(night[i], 1)) /
                            (double(own[i + 2]) / std::max<double>(own[i], 1)));
        }
    }
    const double dark = median(left), blue = median(bluer);
    std::cout << "a building in the sky's light: " << 100 * double(apart) / double(pixels)
              << "% of it apart from the level's own light, at night " << dark << " of it, " << blue
              << " as blue\n";
    if (double(apart) > .01 * double(pixels)) {
        fail("the level's light given as the sky's lights a building differently");
    }
    if (!(dark > .5 * ambient && dark <= 1.1 * ambient)) {
        fail("a building does not darken with the sky");
    }
    if (!(blue > 1.2)) {
        fail("a building does not take the sky's colour");
    }
}

/// The building of cast() drawn where the rock round it lies behind it (`clear`) and in front of it (`sunk`):
/// in the second the rock shadows it. Where it is drawn it has nothing in front of it in either.
void checkRockOnBuilding(const std::vector<std::uint8_t>& clear, const std::vector<std::uint8_t>& sunk) {
    size_t drawn = 0, darker = 0, lighter = 0;
    for (size_t i = 0; i < clear.size(); i += 4) {
        if (clear[i + 3] == 255) {
            drawn++;
            darker += luma(&clear[i]) - luma(&sunk[i]) > 12;
            lighter += luma(&sunk[i]) - luma(&clear[i]) > 4;
        }
    }
    std::cout << "rock round a building: its shadow on "
              << 100 * double(darker) / double(std::max<size_t>(1, drawn)) << "% of the building\n";
    if (drawn < size_t(SIZE) * SIZE / 10) {
        fail("the building is not drawn");
    } else if (darker < drawn / 20) {
        fail("the rock casts no shadow on the building");
    } else if (lighter) {
        fail("the rock in front of a building makes it lighter");
    }
}

/// A building drawn with the rock: `shadowed` and `lit` with it, with and without the sun's shadows; `rock`
/// and `plain` the rock alone. Where the building is drawn, its roof shadows its rear wall, about as deeply
/// as the rock shadows itself: its neutral material takes more ambient light than the rock (.42 of 1 against
/// .3 of 1.1), so that a shadow leaves somewhat more of it. Around it, it shadows the rock behind it down and
/// away from the sun (to the right and below: the sun stands up on the left).
void checkBuilding(const std::vector<std::uint8_t>& shadowed, const std::vector<std::uint8_t>& lit,
                   const std::vector<std::uint8_t>& rock, const std::vector<std::uint8_t>& plain) {
    size_t drawn = 0, darker = 0, bare = 0, cast = 0;
    double drawnX = 0, drawnY = 0, castX = 0, castY = 0;
    std::vector<double> buildingLeft, rockLeft; // what a shadow leaves of the brightness
    for (int y = 0; y < SIZE; y++) {
        for (int x = 0; x < SIZE; x++) {
            const size_t i = (static_cast<size_t>(y) * SIZE + static_cast<size_t>(x)) * 4;
            bool building = false;
            for (size_t c = 0; c < 4; c++) {
                building = building || std::abs(int(lit[i + c]) - int(plain[i + c])) > 2;
            }
            if (building) {
                drawn++;
                drawnX += x;
                drawnY += y;
                darker += luma(&lit[i]) - luma(&shadowed[i]) > 4;
                if (luma(&lit[i]) - luma(&shadowed[i]) > 12) {
                    buildingLeft.push_back(luma(&shadowed[i]) / luma(&lit[i]));
                }
            } else if (plain[i + 3] == 255) {
                bare++;
                if (luma(&plain[i]) - luma(&rock[i]) > 12) {
                    rockLeft.push_back(luma(&rock[i]) / luma(&plain[i]));
                }
                if (luma(&rock[i]) - luma(&shadowed[i]) > 12) {
                    cast++;
                    castX += x;
                    castY += y;
                }
            }
        }
    }
    const double share = double(darker) / double(std::max<size_t>(1, drawn)),
                 onRock = double(cast) / double(std::max<size_t>(1, bare));
    const double leftOnBuilding = median(buildingLeft), leftOnRock = median(rockLeft);
    std::cout << "building: " << 100 * share << "% of it in shadow, which leaves " << 100 * leftOnBuilding
              << "% of its brightness (the rock's shadows " << 100 * leftOnRock << "%); its shadow on "
              << 100 * onRock << "% of the rock around it\n";
    if (drawn < size_t(SIZE) * SIZE / 10) {
        fail("the building is not drawn");
    }
    if (share < .3) {
        fail("the roof of the building does not shadow its rear wall");
    } else if (leftOnBuilding > leftOnRock + .08) {
        fail("a shadow is shallower on the building than on the rock");
    }
    if (onRock < .01) {
        fail("the building casts no shadow on the rock");
    } else if (castX / double(cast) <= drawnX / double(drawn) ||
               castY / double(cast) <= drawnY / double(drawn)) {
        fail("the shadow of the building does not fall away from the sun");
    }
}
} // namespace

int main(int argc, char** argv) {
    if (argc != 4) {
        std::cerr
            << "usage: terrain_shading_tests <terrain fixtures> <terrain material folder> <staged assets>\n";
        return 2;
    }
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        std::cout << "skipped: no video (" << SDL_GetError() << ")\n";
        return 77;
    }
    SDL_GPUDevice* device = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_SPIRV, false, nullptr);
    if (!device) {
        std::cout << "skipped: no SDL GPU device (" << SDL_GetError() << ")\n";
        SDL_Quit();
        return 77;
    }
    int status = 0;
    try {
        const nlohmann::json document =
            nlohmann::json::parse(readText(std::string(argv[1]) + "/golden/reference_s37.json"));
        const terrain::Description description = terrain::fromJson(document.at("terrain").dump());
        const terrain::scene::Scene sceneData = terrain::scene::build(description, terrain::scene::Options{});
        const tp::Descriptor descriptor =
            tp::parseDescriptor(readText(std::string(argv[2]) + "/material.jsonc"));
        const tp::Texture detail = tp::bakeDetail(256), facets = tp::bakeFacets(256);
        const tp::Material material = tp::compile(descriptor, &detail, &facets);
        const tp::PreparedScene withMaterial = tp::prepare(sceneData, &material),
                                clay = tp::prepare(sceneData, nullptr);
        // the same rock in the OchreV1 look (its pigment, not the material: Shading::ochre)
        terrain::Description ochreRock = description;
        ochreRock.visual.version = terrain::ochreVisualVersion;
        ochreRock.visual.params = terrain::VisualParamsV2{}.forBuild();
        const terrain::scene::Scene ochreScene = terrain::scene::build(ochreRock, terrain::scene::Options{});
        const tp::PreparedScene ochre = tp::prepare(ochreScene, &material);

        SDL_Renderer* renderer = SDL_CreateGPURenderer(device, nullptr);
        requireGpu(renderer != nullptr, "Create the compositor");
        SDL_Texture* target =
            SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET, SIZE, SIZE);
        requireGpu(target != nullptr && SDL_SetRenderTarget(renderer, target), "Create the target");
        {
            PainterlyRenderer painter(device, renderer, argv[3]);

            tp::PaintContext context;
            Appearance unshadowed;
            unshadowed.shadows = false;
            // -- the painter's shading, without cast shadows on either side
            const auto check = [&](const std::string& what, const tp::PreparedScene& prepared, tp::Mode mode,
                                   double x, double y, double scale) {
                tp::TileRequest request{x, y, SIZE / scale, SIZE / scale, scale, mode};
                request.shadows = false;
                tp::Image picture;
                tp::Surface surface;
                tp::paintTile(prepared, request, context, picture);
                tp::paintSurface(prepared, request, context, surface);
                const Uploaded tile = upload(device, surface, prepared, mode == tp::Mode::Mask);
                const TerrainQuad quad = tile.quad();
                compare(what, picture, draw(painter, renderer, std::span(&quad, 1), unshadowed));
            };
            check("material", withMaterial, tp::Mode::Material, 384, 64, 1);
            check("clay", clay, tp::Mode::Clay, 256, 128, .5);
            check("ochre", ochre, tp::Mode::Material, 384, 64, 1);
            check("a mask of ochre", ochre, tp::Mode::Mask, 384, 64, 1);
            check("a mask of a Legacy rock", withMaterial, tp::Mode::Mask, 384, 64, 1);

            // -- the shadows, with the neighbours that cast them (the light comes from above on the left)
            const double x = 896, y = 256;
            tp::TileRequest request{x, y, SIZE, SIZE, 1};
            tp::Image picture, plain;
            tp::paintTile(withMaterial, request, context, picture);
            request.shadows = false;
            tp::paintTile(withMaterial, request, context, plain);
            std::vector<Uploaded> block;
            std::vector<TerrainQuad> quads;
            for (int row = -1; row <= 1; row++) {
                for (int column = -1; column <= 1; column++) {
                    tp::Surface surface;
                    tp::paintSurface(withMaterial, {x + SIZE * column, y + SIZE * row, SIZE, SIZE, 1},
                                     context, surface);
                    block.push_back(upload(device, surface, withMaterial));
                }
            }
            for (size_t i = 0; i < block.size(); i++) {
                quads.push_back(block[i].quad(double(i % 3) - 1, double(i / 3) - 1));
            }
            const auto lit = draw(painter, renderer, quads, unshadowed);
            const auto shadowed = draw(painter, renderer, quads, {});
            compareShadows(plain, picture, lit, shadowed);

            // -- a building standing in front of that rock: the front of its section as far in front of the
            // rock as it is deep
            const std::array<buildings::Room, 1> hall{{{.id = u"hall", .bounds = {2, 8, 1.5, 6}}}};
            const auto concrete = cast(hall);
            const auto at = [&quads](double frontZ) {
                std::vector<TerrainQuad> tiles = quads;
                for (TerrainQuad& quad : tiles) {
                    quad.frontZ = frontZ;
                }
                return tiles;
            };
            const auto ahead = at(sceneData.zMin - buildings::defaultDepthM * quads[0].unitsPerMetre);
            checkBuilding(draw(painter, renderer, ahead, {}, concrete),
                          draw(painter, renderer, ahead, unshadowed, concrete), shadowed, lit);
            // and that building among the neighbouring tiles alone, in front of their rock and behind its
            // face
            const auto roundIt = [&](double frontZ) {
                auto tiles = at(frontZ);
                tiles.erase(tiles.begin() + 4); // the tile in the view
                return draw(painter, renderer, tiles, {}, concrete);
            };
            checkRockOnBuilding(roundIt(ahead[0].frontZ),
                                roundIt(sceneData.zMin + 4 * quads[0].unitsPerMetre));

            // -- the buildings' own colours
            for (std::uint32_t k = 0; k < buildings::palettes.size(); k++) {
                buildings::Material pigmented;
                pigmented.palette = k;
                pigmented.seed = k * 1234567891u;
                pigmented.patchM = 2 + .7 * k;
                pigmented.wear = 0;
                checkPigment(painter, renderer, pigmented);
            }
            buildings::Material cracked;
            cracked.crackleCoverage = 1;
            checkRelief(painter, renderer, cracked);
            cracked.seed = 7919;
            cracked.cellM = .6;
            cracked.cellReliefM = .006;
            cracked.crackleM = .2;
            cracked.crackleStrength = 2; // held to the steepest slope in places
            cracked.crackleCoverage = .8;
            checkRelief(painter, renderer, cracked);

            // -- the shadows kept from frame to frame: after the buildings, or what they take of the rock,
            // change, they are those cast anew (as after a frame at another resolution)
            Appearance coarse;
            coarse.shadowDetail = Detail::Half;
            const std::array<buildings::Room, 1> shed{{{.id = u"shed", .bounds = {9, 13, 3, 7}}}};
            const auto other = cast(shed);
            struct Built {
                Buildings buildings;
                std::shared_ptr<const buildings::CutField> cut;
            };
            const auto keeps = [&](const std::string& what, std::span<const TerrainQuad> tiles,
                                   const Built& first, const Built& then) {
                const auto before = draw(painter, renderer, tiles, {}, first.buildings, first.cut);
                const auto kept = draw(painter, renderer, tiles, {}, then.buildings, then.cut);
                draw(painter, renderer, tiles, coarse, then.buildings, then.cut);
                if (kept == before) {
                    fail("nothing changes when " + what);
                } else if (kept != draw(painter, renderer, tiles, {}, then.buildings, then.cut)) {
                    fail("the shadows kept are not those cast anew when " + what);
                }
            };
            const auto level = at(sceneData.zMin);
            const auto hole = cutOut({3, 7, 4, 8}, 30), larger = cutOut({3, 11, 4, 8}, 30);
            keeps("a building comes", ahead, {}, {concrete, {}});
            keeps("a building changes", ahead, {concrete, {}}, {other, {}});
            keeps("a building goes", ahead, {other, {}}, {});
            keeps("a cut comes", level, {}, {{}, hole});
            keeps("a cut changes", level, {{}, hole}, {{}, larger});
            keeps("a cut goes", level, {{}, larger}, {});

            // -- and after the light turned, the view moved on, or both at once with a building that comes or
            // goes: the depth kept is that cast anew
            struct Step {
                const char* what;
                float turned;
                Camera camera;
                bool built;
                bool keepsDepth; ///< Nothing but the light changes: no depth is cast.
            };
            constexpr Camera still{{8, 8}, 1}, aside{{13.3, 10.1}, 1}, closer{{9, 7}, 1.7};
            constexpr std::array steps{Step{"the view stands", 0, still, true, false},
                                       Step{"the light turns", .02f, still, true, true},
                                       Step{"the light turns on", .04f, still, true, true},
                                       Step{"it turns and the building goes", .06f, still, false, false},
                                       Step{"it turns and the view moves", .08f, aside, false, false},
                                       Step{"the light stands", .08f, aside, false, true},
                                       Step{"the view moves back", .08f, still, false, false},
                                       Step{"it turns to the other side", 1.1f, still, false, false},
                                       Step{"the view comes closer", 1.1f, closer, true, false},
                                       Step{"it turns closer", 1.12f, closer, true, true}};
            ShadowWork work; // what the last of them took
            const auto seenAt = [&](const Step& step, Detail fineness) {
                Appearance look;
                look.shadowDetail = fineness;
                look.sky = SkyLight{.towards = {-.55f + step.turned, -.5f, .67f}};
                requireGpu(SDL_SetRenderDrawColor(renderer, 0, 0, 0, 0) && SDL_RenderClear(renderer),
                           "Clear the target");
                const Backdrop backdrop{.rock = ahead, .buildings = step.built ? concrete : Buildings{}};
                work = painter.draw(step.camera, {SIZE, SIZE, SIZE, SIZE}, look, true, backdrop).shadows;
                return readBack(renderer);
            };
            std::vector<std::vector<std::uint8_t>> kept;
            for (const Step& step : steps) {
                kept.push_back(seenAt(step, Detail::Full));
                if (step.keepsDepth && work.depth != 0) {
                    fail(std::string{"depth is cast though only "} + step.what);
                }
            }
            for (size_t i = 0; i < steps.size(); ++i) {
                seenAt(steps[i], Detail::Half);
                const auto anew = seenAt(steps[i], Detail::Full);
                // The lattice to compare with begins elsewhere, which rounds some texels' depths another way.
                const auto [apart, most] = between(anew, kept[i]);
                if (apart > anew.size() / 2000 || most > 8) {
                    std::cout << steps[i].what << ": " << apart << " channels apart, by up to " << most
                              << "\n";
                    fail(std::string{"the shadows are not those cast anew when "} + steps[i].what);
                }
                if (work.cause != ShadowWork::Cause::Scale) {
                    fail("the shadows to compare with are not cast anew");
                }
                if (i > 0 && kept[i] == kept[i - 1] && steps[i].turned != steps[i - 1].turned) {
                    fail(std::string{"nothing changes when "} + steps[i].what);
                }
            }

            // -- only the buildings' triangles near what is drawn: the same picture as with all of them, in
            // views that show much, little and nothing of the building, or let it reach in over one edge
            // only, and its shadows with them
            size_t given = 0, all = 0, away = 0;
            for (const auto& tiles : {std::span<const TerrainQuad>{ahead}, std::span<const TerrainQuad>{}}) {
                for (const auto& [centre, zoom] : {std::pair{WorldPoint{8, 8}, 1.},
                                                   {WorldPoint{8, 8}, 6.},
                                                   {WorldPoint{11.4, 4.2}, 12.},
                                                   {WorldPoint{3, 12.5}, 3.},
                                                   {WorldPoint{-5, 8}, 1.},
                                                   {WorldPoint{15, 8}, 1.},
                                                   {WorldPoint{8, -5.5}, 1.},
                                                   {WorldPoint{8, 13.5}, 1.},
                                                   {WorldPoint{8, 8}, .2},
                                                   {WorldPoint{300, 8}, 1.}}) {
                    std::array<std::vector<std::uint8_t>, 2> pictures;
                    for (const bool near : {false, true}) {
                        Appearance look;
                        look.nearBuildings = near;
                        look.shadowDetail = Detail::Half; // nothing it shows or casts stays for the next
                        painter.draw(still, {SIZE, SIZE, SIZE, SIZE}, look, true,
                                     {.rock = tiles, .buildings = concrete});
                        look.shadowDetail = Detail::Full;
                        requireGpu(SDL_SetRenderDrawColor(renderer, 0, 0, 0, 0) && SDL_RenderClear(renderer),
                                   "Clear the target");
                        const auto stats = painter.draw({centre, zoom}, {SIZE, SIZE, SIZE, SIZE}, look, true,
                                                        {.rock = tiles, .buildings = concrete});
                        pictures[near] = readBack(renderer);
                        if (near) {
                            given += stats.buildings.picture;
                            away = stats.buildings.picture; // of the last view
                            all += stats.buildings.all;
                        } else if (stats.buildings.picture != stats.buildings.all) {
                            fail("not all triangles are drawn when all are asked for");
                        }
                    }
                    if (pictures[0] != pictures[1]) {
                        fail("the triangles near the view do not make the picture of all of them");
                    }
                }
            }
            std::cout << "triangles of the building near ten views: " << given << " of " << all << "\n";
            if (given == 0 || given >= all || away != 0) {
                fail("views are given triangles that are far from them");
            }

            // -- shadows whose resolution goes in steps while the view zooms: most are kept on the way, they
            // look nearer to those of the screen's resolution than those of half of it do, and those of the
            // view at rest are the same
            const auto zoomed = [&](double zoom, bool inSteps, Detail fineness) {
                Appearance look;
                look.stepShadowScale = inSteps;
                look.shadowDetail = fineness;
                requireGpu(SDL_SetRenderDrawColor(renderer, 0, 0, 0, 0) && SDL_RenderClear(renderer),
                           "Clear the target");
                const Backdrop backdrop{.rock = ahead, .buildings = concrete};
                work = painter.draw({{8, 8}, zoom}, {SIZE, SIZE, SIZE, SIZE}, look, true, backdrop).shadows;
                return readBack(renderer);
            };
            constexpr int zoomFrames = 48, restFrames = 12;
            for (const double across : {2., .5}) { // in, and out
                struct Seen {
                    std::vector<std::vector<std::uint8_t>> frames;
                    int cast{}; ///< Frames that cast depth.
                };
                const auto zooming = [&](bool inSteps, Detail fineness) {
                    Seen seen;
                    zoomed(1, inSteps, fineness);
                    for (int i = 1; i <= zoomFrames + restFrames; ++i) {
                        const double way = std::min(double(i) / zoomFrames, 1.);
                        seen.frames.push_back(zoomed(std::pow(across, way), inSteps, fineness));
                        seen.cast += work.depth > 0 ? 1 : 0;
                    }
                    return seen;
                };
                const Seen own = zooming(false, Detail::Full), half = zooming(false, Detail::Half),
                           stepped = zooming(true, Detail::Full);
                if (own.cast < zoomFrames || stepped.cast > 6) {
                    fail("shadows whose resolution goes in steps are not kept while the view zooms");
                }
                // The mean difference of a channel to the shadows at the screen's resolution, over the way.
                const auto off = [&own](const Seen& seen) {
                    double sum = 0;
                    for (size_t i = 0; i < zoomFrames; ++i) {
                        for (size_t c = 0; c < own.frames[i].size(); ++c) {
                            sum += std::abs(int(own.frames[i][c]) - int(seen.frames[i][c]));
                        }
                    }
                    return sum / zoomFrames / double(own.frames.front().size());
                };
                std::cout << "zooming by " << across << ": depth cast in " << stepped.cast
                          << " frames in steps, in " << own.cast << " without; a channel off by "
                          << off(stepped) << " in steps, " << off(half) << " at half the resolution\n";
                if (off(stepped) == 0 || off(stepped) >= off(half)) {
                    fail("shadows whose resolution goes in steps do not look like the others");
                }
                if (own.frames.back() != stepped.frames.back()) {
                    fail("a view at rest after zooming does not have its own shadows");
                }
            }

            // -- shadows that keep the direction they were cast in while the light goes on: nothing is cast,
            // and they are those of that direction, whatever lights the rest
            const auto lookAt = [](float turned, float strength) {
                Appearance look;
                look.sky = SkyLight{.towards = {-.55f + turned, -.5f, .67f}, .direct = strength};
                return look;
            };
            const auto shown = [&](const Appearance& look) {
                requireGpu(SDL_SetRenderDrawColor(renderer, 0, 0, 0, 0) && SDL_RenderClear(renderer),
                           "Clear the target");
                const Backdrop backdrop{.rock = ahead, .buildings = concrete};
                work = painter.draw(still, {SIZE, SIZE, SIZE, SIZE}, look, true, backdrop).shadows;
                return readBack(renderer);
            };
            const Appearance early = lookAt(0, 1), late = lookAt(.3f, 1);
            Appearance held = late, own = early;
            held.shadowRay = shadowRay(*early.sky, early.perspective);
            own.shadowRay = held.shadowRay;
            const auto fromEarly = shown(early);
            if (shown(own) != fromEarly || work.rays != 0) {
                fail("a light's own ray does not cast its own shadows");
            }
            const auto behind = shown(held);
            if (work.rays != 0 || work.depth != 0) {
                fail("shadows that keep their direction are cast again");
            }
            if (behind == fromEarly || behind == shown(late)) {
                fail("the light does not go on while its shadows keep their direction");
            }

            // -- a light that gives nothing casts nothing, and looks like one too faint to see; when it comes
            // back its shadows are there at once
            const auto faint = shown(lookAt(.5f, 1e-6f));
            if (work.rays == 0) {
                fail("a faint light casts no shadows");
            }
            if (const auto [apart, most] = between(shown(lookAt(.5f, 0)), faint);
                apart > faint.size() / 10000 || most > 1) {
                fail("a light that gives nothing changes the picture");
            }
            shown(lookAt(.6f, 0));
            if (work.rays != 0) {
                fail("a light that gives nothing casts shadows");
            }
            const auto back = shown(lookAt(.6f, 1));
            if (work.rays == 0) {
                fail("a light that comes back casts no shadows");
            }
            shown(early);
            if (shown(lookAt(.6f, 1)) != back) {
                fail("a light that comes back casts shadows of another time");
            }

            // -- that building in the sky's light: the level's own, and a night without a moon
            Appearance same, night;
            same.sky = SkyLight{.towards = sunlight(Perspective{})};
            night.sky = SkyLight{.direct = 0, .ambient = .35f, .ambientColour = {.5f, .64f, 1}};
            checkSky(draw(painter, renderer, ahead, {}, concrete),
                     draw(painter, renderer, ahead, same, concrete),
                     draw(painter, renderer, ahead, night, concrete), .35, {40, 120, 40, 88});

            // -- a building set into that rock, over all of the tile in the view: its front at the nearest
            // rock, its rear wall behind most of it
            const auto around = at(sceneData.zMin);
            auto dugOut = around;
            dugOut.erase(dugOut.begin() + 4); // the tile in the view, which the building covers
            const std::array<buildings::Room, 1> vault{{{.id = u"vault", .bounds = {-1, 17, -1, 17}}}};
            const auto cave = cast(vault);
            const auto taken = takenBy(vault);
            checkTakenRock(draw(painter, renderer, around, {}, cave, taken),
                           draw(painter, renderer, dugOut, {}, cave, taken),
                           draw(painter, renderer, around, {}, cave));

            // -- a lamp above the standing building's roof, half a metre over it in the plane characters move
            // in
            Lamp above;
            above.position = {5, .2};
            above.reachM = 8;
            above.strength = 8;
            Appearance lampLit, openLamp = unshadowed;
            lampLit.lamps = openLamp.lamps = {above};
            const auto hallDark = draw(painter, renderer, ahead, {}, concrete);
            checkLampShadow(21, draw(painter, renderer, ahead, lampLit, concrete), hallDark,
                            draw(painter, renderer, ahead, openLamp, concrete),
                            draw(painter, renderer, ahead, unshadowed, concrete));

            // -- a lamp in that building lights the rear wall behind it, with nothing between them
            Lamp inside;
            inside.position = {5, 3.5};
            inside.reachM = 6;
            inside.strength = 4;
            Appearance lampInside;
            lampInside.lamps = {inside};
            const double inHall =
                brightening(hallDark, draw(painter, renderer, ahead, lampInside, concrete), 64, 44, 96, 80);
            std::cout << "lamp in a building: its rear wall " << inHall << " brighter\n";
            if (!(inHall > 20)) {
                fail("a lamp in a building does not light its rear wall");
            }
            // -- the metal and the glass of a lamp cast into it shadow it neither from that lamp nor from a
            // sun standing low in front of it
            const auto withBar = [&](Appearance look) {
                return [&, look](std::optional<buildings::Stuff> stuff, bool shadows) {
                    Appearance as = look;
                    as.shadows = shadows;
                    return draw(painter, renderer, ahead, as, stuff ? barred(hall, *stuff) : concrete);
                };
            };
            checkFittingShadow("a lamp", withBar(lampInside));
            checkFittingShadow("the sun", withBar({.sky = SkyLight{.towards = {-.5f, -.1f, .85f}}}));
            const auto litBy = [&](std::vector<Lamp> lamps, bool shadows) {
                Appearance look = shadows ? Appearance{} : unshadowed;
                look.lamps = std::move(lamps);
                return draw(painter, renderer, ahead, look, concrete);
            };
            Lamp hung = inside;
            hung.strength = .5f;
            checkHung(hung, 80, 56, litBy);
            // -- a light strip over that building's roof, whose edge shadows the rear wall
            Lamp strip = above;
            strip.position = {5, -.4};
            strip.reachM = 40;
            strip.stripLengthM = 5;
            checkStrip(strip, litBy);
            // -- a model in that building takes the light from its rear wall: that of a sun standing low in
            // front of it, which reaches the wall under the roof, and a lamp's
            Appearance lowSun;
            lowSun.sky = SkyLight{.towards = {-.5f, -.1f, .85f}};
            const auto uploaded = painter.uploadModel(post(.6f, 2));
            const auto upright = model::restPalette(post(.6f, 2));
            const auto onBuilding = [&](const std::string& light, const Appearance& look, WorldPoint where,
                                        double depthM) {
                const ModelInstance instance{
                    .model = uploaded, .origin = where, .depthM = depthM, .palette = upright};
                Appearance open = look;
                open.shadows = false;
                const auto drawn = [&](const Appearance& as, std::span<const ModelInstance> models) {
                    return draw(painter, renderer, ahead, as, concrete, {}, {}, models);
                };
                checkModelOnBuilding(light, drawn(look, {}), drawn(look, {&instance, 1}), drawn(open, {}),
                                     drawn(open, {&instance, 1}), {34, 126, 26, 100});
            };
            onBuilding("in a low sun", lowSun, {6, 4.2}, 2);
            onBuilding("in a lamp's light", lampInside, {5, 3.5}, 1);
            // -- a model there with daylight: all of it everywhere, and dark inside (the light thrown about,
            // no sun), with and without a lamp
            {
                const ModelInstance instance{
                    .model = uploaded, .origin = {5, 3.5}, .depthM = 1, .palette = upright};
                const auto there = [&](const Appearance& look,
                                       std::shared_ptr<const geometry::Daylight> day) {
                    return draw(painter, renderer, ahead, look, concrete, {}, std::move(day), {&instance, 1});
                };
                const auto darkInside = daylightOver({2, 8, 1.4, 5.6}, .4, 0);
                checkDaylight(hallDark, there({}, {}), there({}, daylightOver({0, 0, 0, 0}, 1, 1)),
                              there({}, darkInside), there(lampInside, darkInside));
                // where no day comes the building is darker and bluer too, and only there
                const auto open = there({}, {}), shut = there({}, daylightOver({2, 8, 1.4, 5.6}, 1, 1, 0));
                const auto mean = [](const std::vector<std::uint8_t>& ofRoom, int px, int py) {
                    const auto* texel = &ofRoom[(size_t(py) * SIZE + size_t(px)) * 4];
                    return std::pair{luma(texel), double(texel[2]) / std::max<int>(1, texel[0])};
                };
                size_t changed = 0, wrong = 0;
                for (size_t i = 0; i < open.size(); i += 4) {
                    if (std::abs(luma(&open[i]) - luma(&shut[i])) > 2) {
                        ++changed;
                        wrong += luma(&shut[i]) > luma(&open[i]);
                    }
                }
                const auto [dayLuma, dayBlue] = mean(open, 100, 40);
                const auto [nightLuma, nightBlue] = mean(shut, 100, 40);
                std::cout << "a room where it is always night: " << changed << " pixels change, " << wrong
                          << " get brighter; its wall " << nightLuma << " of " << dayLuma << ", "
                          << nightBlue / dayBlue << " as blue\n";
                if (changed < 2000 || changed > open.size() / 4 * 9 / 10 || wrong > 0 ||
                    !(nightLuma < .75 * dayLuma) || !(nightBlue > 1.2 * dayBlue)) {
                    fail("a room under the ground is not lit as at night");
                }
            }
            painter.releaseModel(uploaded);

            // -- the lamp, on that tile, over the rock nearest its centre, with the plane characters move in
            // (and so the lamp) 0.6 m in front of it
            Lamp lamp;
            lamp.strength = 1;
            std::vector<TerrainQuad> before = quads;
            tp::Surface centre;
            tp::paintSurface(withMaterial, request, context, centre);
            double nearest = 1e9;
            for (int py = 0; py < SIZE; py++) {
                for (int px = 0; px < SIZE; px++) {
                    const double d = std::hypot(px - SIZE / 2, py - SIZE / 2);
                    if (plain.rgba[(size_t(py) * SIZE + size_t(px)) * 4 + 3] == 255 && d < nearest) {
                        nearest = d;
                        lamp.position = {(px + .5) / 16, (py + .5) / 16};
                        // the rock's depth there (Surface::geometry)
                        const double z =
                            centre.geometry[(size_t(py) * SIZE + size_t(px)) * 4 + 2] / 16. + sceneData.zMin;
                        for (TerrainQuad& quad : before) {
                            quad.frontZ = z - (.6 + Perspective{}.gameplayDepthM()) * quad.unitsPerMetre;
                        }
                    }
                }
            }
            Appearance lamped = unshadowed;
            lamped.lamps = {lamp};
            checkLamp(lit, draw(painter, renderer, before, lamped), plain, lamp);

            // -- what the shadows cost: a 1920 x 1080 view of that rock, again and again
            SDL_Texture* wide =
                SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET, 1920, 1080);
            requireGpu(wide != nullptr && SDL_SetRenderTarget(renderer, wide), "Create the wide target");
            std::vector<TerrainQuad> view;
            for (int row = -3; row <= 6; row++) {
                for (int column = -4; column <= 12; column++) {
                    // the plane characters move in 0.6 m in front of the nearest rock
                    view.push_back(block[size_t((row + 3) % 3 * 3 + (column + 4) % 3)].quad(
                        column, row, sceneData.zMin - (.6 + Perspective{}.gameplayDepthM()) * 16));
                }
            }
            // a town over the middle of the view, whether seen from afar or close up
            std::vector<buildings::Room> town;
            for (int i = 0; i < 12; i++) {
                const double left = 24 + i % 6 * 12., bottom = i < 6 ? 34. : 44.;
                town.push_back({.id = u"house" + std::u16string(1, char16_t(u'a' + i)),
                                .bounds = {left, left + 9, bottom - 5, bottom}});
            }
            const auto houses = cast(town);
            const Viewport hd{1920, 1080, 1920, 1080};
            for (const double ppm : {16., 64.}) { // the level from afar, and as a player sees it
                const Camera camera{{60, 33.75}, ppm / 108};
                // `movedM`: how far the view moves from frame to frame; `anew`: with another pattern each
                const auto cost = [&](const Appearance& look, const Buildings& built = {}, double movedM = 0,
                                      bool anew = false) {
                    std::vector<double> ms;
                    for (int frame = 0; frame < 12; frame++) {
                        Camera seen = camera;
                        seen.center.x += movedM * frame;
                        buildings::Material made;
                        made.seed = anew ? std::uint32_t(frame) : 0;
                        ms.push_back(
                            painter
                                .draw(seen, hd, look, true,
                                      Backdrop{.rock = view, .buildings = built, .buildingMaterial = made})
                                .fenceMs);
                        SDL_RenderPresent(renderer);
                    }
                    std::ranges::sort(ms);
                    return ms[ms.size() / 2];
                };
                Appearance lamps; // four lamps of 4 m spread across the view
                for (int i = 0; i < 4; i++) {
                    Lamp in;
                    in.position = {57.5 + (i - 1.5) * 25 * 16 / ppm, 32.5 + (i - 1.5) * 5 * 16 / ppm};
                    in.strength = 1;
                    lamps.lamps.push_back(in);
                }
                const double withShadows = cost({}), without = cost(unshadowed), withLamps = cost(lamps);
                std::cout << "1920 x 1080 at " << ppm << " px per metre: " << withShadows
                          << " ms with the shadows, " << without << " ms without, " << withLamps
                          << " ms with four lamps' too; " << cost({}, houses) << " ms with "
                          << houses->size() / 3 << " triangles of buildings and the shadows, "
                          << cost(unshadowed, houses) << " ms without, " << cost(lamps, houses)
                          << " ms with the four lamps too; without shadows "
                          << cost(unshadowed, houses, 64 / ppm)
                          << " ms when every frame uncovers a strip of 64 pixels of them, "
                          << cost(unshadowed, houses, 0, true)
                          << " ms when the relief of all in view is worked out anew (GPU, median)\n";
            }
            SDL_SetRenderTarget(renderer, target);
            SDL_DestroyTexture(wide);
        }
        {
            PainterlyRenderer testRenderer(device, renderer, argv[3]);
            occlusionPictures(testRenderer, renderer);
        }
        SDL_DestroyTexture(target);
        SDL_DestroyRenderer(renderer);
    } catch (const std::exception& failure) {
        std::cerr << "FAIL " << failure.what() << '\n';
        status = 1;
    }
    SDL_DestroyGPUDevice(device);
    SDL_Quit();
    if (failures) {
        std::cerr << failures << " failure(s)\n";
        return 1;
    }
    return status;
}
