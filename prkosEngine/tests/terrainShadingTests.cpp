// Checks the rock's lighting on the GPU against the terrain painter. A tile painted as its surface and lit by
// the renderer (PainterlyRenderer::draw with a Backdrop) gives the picture paintTile() paints without cast
// shadows, to within the rounding of the surface, with the material, in Clay, in the OchreV1 look and as a
// mask of it (shown unlit; a Legacy rock has none and is painted in Clay). With the neighbours that cast
// shadows into it, the shadows the renderer casts lie where the painter's do. A room standing in front of the
// rock shadows it, down and away from the sun, and its roof shadows its rear wall, as deeply as the rock's
// shadows and keeping the paint's colour, from the sun and from a lamp above it. The rock dug out of a room
// does not shadow it. A building set into the rock (Backdrop::buildings) shadows the rock and itself as a
// room does, the rock shadows it, and lamps light it as they light a room; it takes the shadows of the
// models, and the sky's light when a day passes; its colours are those prkos::buildings::pigmentShares()
// gives for the places its surface lies at, in every palette's and pattern's order, and its normals those of
// prkos::buildings::reliefAt(), from close up and over the coarser pixels of afar. The shadows kept from
// frame to frame are those cast anew after a building, or what buildings take of the rock, came, changed or
// went. Daylight (prkos/geometry/daylight.hpp) darkens a room where it lets in less light, changes nothing
// where it lets in all of it, and leaves its lamps' light. The lamp brightens the rock near it and leaves the
// rest as it was. Prints what the shadows cost in a 1920 x 1080 view, from afar and close up, also with four
// lamps and with buildings.
//
//     terrain_shading_tests <terrain fixtures> <terrain material folder> <staged assets>
//
// It needs an SDL GPU device (no window) and exits with 77, skipped, without one.
#include "prkos/procgen/buildings/extrusion.hpp"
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
    /// Rooms stand at `frontZ`.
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
/// The renderer drawing the tile at (0, 0) of `tiles`, `scene` and `buildings` over transparent black, read
/// back: RGBA8, premultiplied.
std::vector<std::uint8_t> draw(PainterlyRenderer& painter, SDL_Renderer* renderer,
                               std::span<const TerrainQuad> tiles, const Appearance& look,
                               std::span<const Instance> scene = {},
                               std::shared_ptr<const geometry::Daylight> daylight = {},
                               Buildings buildings = {}, std::shared_ptr<const buildings::CutField> cut = {},
                               std::span<const ModelInstance> models = {}) {
    const Viewport viewport{SIZE, SIZE, SIZE, SIZE};
    const Camera camera{{8, 8}, 1}; // 16 pixels per metre
    requireGpu(SDL_SetRenderDrawColor(renderer, 0, 0, 0, 0) && SDL_RenderClear(renderer), "Clear the target");
    painter.draw(scene, camera, viewport, look, true,
                 Backdrop{.behind = tiles,
                          .front = {},
                          .daylight = std::move(daylight),
                          .cut = std::move(cut),
                          .buildings = std::move(buildings)},
                 models);
    return readBack(renderer);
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
double chroma(const std::uint8_t* p) {
    return std::max({p[0], p[1], p[2]}) - std::min({p[0], p[1], p[2]});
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

/// The room of room({2, 1}), or the building in its place, under a lamp above it and in front of it, drawn
/// with and without the shadows, each with and without the lamp. The roof shadows the rear wall from the
/// lamp, so the lamp brightens the wall less with the shadows than without them; it lights the face running
/// back from the roof alike.
/// @param top The first of the three rows of pixels in the middle of the roof's top face.
void checkLampShadow(const std::string& what, int top, const std::vector<std::uint8_t>& shadowedLamp,
                     const std::vector<std::uint8_t>& shadowed, const std::vector<std::uint8_t>& lamp,
                     const std::vector<std::uint8_t>& plain) {
    // 16 pixels per metre: from 4 to 6 m across, the rear wall from 2.75 to 5 m down
    const double wall = brightening(shadowed, shadowedLamp, 64, 44, 96, 80),
                 openWall = brightening(plain, lamp, 64, 44, 96, 80),
                 roof = brightening(shadowed, shadowedLamp, 64, top, 96, top + 3),
                 openRoof = brightening(plain, lamp, 64, top, 96, top + 3);
    std::cout << "lamp above a " << what << ": its rear wall " << wall << " brighter with the shadows, "
              << openWall << " without; its roof " << roof << " and " << openRoof << "\n";
    if (!(openWall > 4)) {
        fail("the lamp does not light the rear wall");
    } else if (!(wall < .4 * openWall)) {
        fail("the roof does not shadow the rear wall from the lamp");
    }
    if (!(roof > .7 * openRoof && openRoof > 4)) {
        fail("the lamp does not light the roof alike with and without the shadows");
    }
}

/// A room `width` wide, `height` high and 2.5 m deep with its top-left corner at `corner` (level metres): a
/// roof and a floor, each with the face running back from its upper edge, and the rear wall between them;
/// `dug` into the ground (architecture::Building::excavation) or standing.
std::vector<Instance> room(WorldPoint corner, double width = 6, double height = 5, bool dug = false) {
    using architecture::RoomPiece;
    using architecture::RoomRole;
    const double x = corner.x, y = corner.y, r = x + width, h = height;
    auto b = std::make_shared<architecture::Building>();
    b->owner = u"room";
    b->bounds = {x, r, y, y + h};
    if (dug) {
        b->excavation = architecture::Cavity{b->bounds, true};
    }
    b->wallDepth = 2.5;
    b->meshIdentity = std::make_shared<int>(1);
    b->rearIdentity = std::make_shared<int>(2);
    b->profiles["roof"] = {{x, y + .4}, {r, y + .4}};
    b->profiles["floor"] = {{x, y + h - .4}, {r, y + h - .4}};
    RoomPiece rear{u"rear",
                   {},
                   "rear",
                   RoomRole::Back,
                   {true, false, false, true, true},
                   {{x, y + .4}, {r, y + .4}, {r, y + h - .4}, {x, y + h - .4}},
                   {},
                   {}};
    RoomPiece roof{u"roof",
                   {},
                   "roof",
                   RoomRole::Roof,
                   {true, true, false, true, true},
                   {{x, y}, {r, y}, {r, y + .4}, {x, y + .4}},
                   {},
                   {}};
    RoomPiece floor{u"floor",
                    {},
                    "floor",
                    RoomRole::Floor,
                    {true, true, true, true, true},
                    {{x, y + h - .4}, {r, y + h - .4}, {r, y + h}, {x, y + h}},
                    {},
                    {}};
    for (RoomPiece* piece : {&rear, &roof, &floor}) {
        piece->depthM = 2.5;
    }
    roof.tops.push_back({{{x, y}, {r, y}}, 2.5, false});
    floor.tops.push_back({{{x, y + h - .4}, {r, y + h - .4}}, 2.5, true});
    b->shell = {rear, roof, floor};
    std::vector<Instance> scene(2);
    for (Instance& instance : scene) {
        instance.rear = true;
        instance.facade = b;
        // a painted skin (the room and each of its pieces), so that a shadow can be seen to keep its colour
        instance.skinNames.assign(4, "seed-and-sprocket-d");
        instance.variation = 1;
    }
    scene[0].rearEnvelope = true;
    return scene;
}

/// A room dug into the rock, drawn with the shadows over the rock it is dug into (`dug`) and with that rock
/// taken away (`without`): the rock dug out of it is not there to shadow it, so the two are the same.
void checkDugRoom(const std::vector<std::uint8_t>& dug, const std::vector<std::uint8_t>& without) {
    size_t differ = 0;
    for (size_t i = 0; i < dug.size(); i += 4) {
        bool apart = false;
        for (size_t c = 0; c < 4; c++) {
            apart = apart || std::abs(int(dug[i + c]) - int(without[i + c])) > 2;
        }
        differ += apart;
    }
    std::cout << "room dug into the rock: " << differ << " of " << dug.size() / 4
              << " pixels change with the rock dug out of it\n";
    if (differ > dug.size() / 4 / 1000) {
        fail("the rock dug out of a room still shadows it");
    }
}

/// Daylight over the view (8 m around its centre): all of it, but `sky` and `sun` in the box.
std::shared_ptr<const geometry::Daylight> daylightOver(Bounds box, double sky, double sun) {
    auto d = std::make_shared<geometry::Daylight>();
    d->corner = {-8, -8};
    d->cell = .25;
    d->width = d->height = 129;
    d->light.assign(size_t(d->width) * d->height * 2, 255);
    for (int j = 0; j < d->height; j++) {
        for (int i = 0; i < d->width; i++) {
            const double x = d->corner.x + i * d->cell, y = d->corner.y + j * d->cell;
            if (x >= box.left && x <= box.right && y >= box.top && y <= box.bottom) {
                const size_t k = (size_t(j) * d->width + i) * 2;
                d->light[k] = std::uint8_t(std::lround(sky * 255));
                d->light[k + 1] = std::uint8_t(std::lround(sun * 255));
            }
        }
    }
    return d;
}
/// The mean brightness of the pixels in a box of the view, in pixels.
double brightness(const std::vector<std::uint8_t>& rgba, int left, int top, int right, int bottom) {
    double sum = 0;
    for (int y = top; y < bottom; y++) {
        for (int x = left; x < right; x++) {
            const size_t i = (size_t(y) * SIZE + x) * 4;
            sum += (rgba[i] + rgba[i + 1] + rgba[i + 2]) / 3.;
        }
    }
    return sum / ((right - left) * (bottom - top));
}
/// A room standing in the open drawn without daylight (`plain`), with all of it everywhere (`full`), dark
/// inside (`dark`) and so with a lamp in it (`lamp`, against `plainLamp` without daylight): all of the light
/// changes nothing, a dark inside darkens the room's rear wall and not the rock beside it, and the lamp
/// still lights the dark room.
void checkDaylight(const std::vector<std::uint8_t>& plain, const std::vector<std::uint8_t>& full,
                   const std::vector<std::uint8_t>& dark, const std::vector<std::uint8_t>& lamp) {
    size_t differ = 0;
    for (size_t i = 0; i < plain.size(); i++) {
        differ += std::abs(int(plain[i]) - int(full[i])) > 1;
    }
    // the rear wall: the room stands from 2 to 8 m and from 1 to 6 m, 16 pixels a metre, drawn a third of a
    // metre lower and its rear wall 2.5 m back, so 0.44 m higher
    const double wall = brightness(plain, 48, 32, 112, 72), wallDark = brightness(dark, 48, 32, 112, 72),
                 wallLamp = brightness(lamp, 48, 32, 112, 72), rock = brightness(plain, 160, 160, 240, 240),
                 rockDark = brightness(dark, 160, 160, 240, 240);
    std::cout << "daylight: " << differ << " channels change with all of it; the rear wall " << wall
              << ", dark inside " << wallDark << ", with a lamp " << wallLamp << "; the rock beside it "
              << rock << " and " << rockDark << "\n";
    if (differ > 0) {
        fail("all of the daylight changes the picture");
    }
    if (!(wallDark < .75 * wall)) {
        fail("a dark inside does not darken the room");
    }
    if (std::abs(rockDark - rock) > .5) {
        fail("a room's daylight changes the rock beside it");
    }
    if (!(wallLamp > wallDark + 10)) {
        fail("a lamp does not light a dark room");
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
        painter.draw({}, camera, {SIZE, SIZE, SIZE, SIZE}, look, true,
                     Backdrop{.behind = {}, .front = {}, .buildings = shown, .buildingMaterial = made});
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

/// A room drawn with the rock: `shadowed` and `lit` with it, with and without the sun's shadows; `rock` and
/// `plain` the rock alone. Where the room is drawn, its roof shadows its rear wall, as deeply as the rock
/// shadows itself (one light for both), leaving more of the paint's colour than of its brightness; around it,
/// it shadows the rock behind it down and away from the sun (to the right and below: the sun stands up on the
/// left). `what` is a room, `painted`, or a building of bare concrete, whose neutral material takes more
/// ambient light than the rock (.42 of 1 against .3 of 1.1), so that a shadow leaves somewhat more of it.
void checkRoom(const std::string& what, bool painted, const std::vector<std::uint8_t>& shadowed,
               const std::vector<std::uint8_t>& lit, const std::vector<std::uint8_t>& rock,
               const std::vector<std::uint8_t>& plain) {
    size_t drawn = 0, darker = 0, bare = 0, cast = 0;
    double drawnX = 0, drawnY = 0, castX = 0, castY = 0;
    std::vector<double> roomLeft, rockLeft; // what a shadow leaves of the brightness
    std::vector<double> colourLeft;         // ... and of the room's colour
    for (int y = 0; y < SIZE; y++) {
        for (int x = 0; x < SIZE; x++) {
            const size_t i = (static_cast<size_t>(y) * SIZE + static_cast<size_t>(x)) * 4;
            bool room = false;
            for (size_t c = 0; c < 4; c++) {
                room = room || std::abs(int(lit[i + c]) - int(plain[i + c])) > 2;
            }
            if (room) {
                drawn++;
                drawnX += x;
                drawnY += y;
                darker += luma(&lit[i]) - luma(&shadowed[i]) > 4;
                if (luma(&lit[i]) - luma(&shadowed[i]) > 12) {
                    roomLeft.push_back(luma(&shadowed[i]) / luma(&lit[i]));
                    if (chroma(&lit[i]) > 10) {
                        colourLeft.push_back(chroma(&shadowed[i]) / chroma(&lit[i]));
                    }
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
    const double leftInRoom = median(roomLeft), leftOnRock = median(rockLeft), colour = median(colourLeft);
    std::cout << what << ": " << 100 * share << "% of it in shadow, which leaves " << 100 * leftInRoom
              << "% of its brightness (the rock's shadows " << 100 * leftOnRock << "%)";
    if (painted) {
        std::cout << " and " << 100 * colour << "% of its colour";
    }
    std::cout << "; its shadow on " << 100 * onRock << "% of the rock around it\n";
    if (drawn < size_t(SIZE) * SIZE / 10) {
        fail("the " + what + " is not drawn");
    }
    if (share < .3) {
        fail("the roof of the " + what + " does not shadow its rear wall");
    } else if (leftInRoom > leftOnRock + (painted ? .03 : .08)) {
        fail("a shadow is shallower on the " + what + " than on the rock");
    } else if (!painted) {
        // bare concrete has no colour to keep
    } else if (colourLeft.size() < roomLeft.size() / 4 || colour < leftInRoom + .2) {
        // (taking the sun's sheen away leaves a tenth more of the colour than of the brightness by itself)
        fail("a shadow takes as much of the room's colour as of its brightness");
    }
    if (onRock < .01) {
        fail("the " + what + " casts no shadow on the rock");
    } else if (castX / double(cast) <= drawnX / double(drawn) ||
               castY / double(cast) <= drawnY / double(drawn)) {
        fail("the shadow of the " + what + " does not fall away from the sun");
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

            // -- a room standing in front of that rock: 2.5 m deep, its rear wall as near as the nearest rock
            std::vector<TerrainQuad> standing = quads;
            for (TerrainQuad& quad : standing) {
                quad.frontZ = sceneData.zMin - 2.5 * quad.unitsPerMetre;
            }
            const auto building = room({2, 1});
            checkRoom("room", true, draw(painter, renderer, standing, {}, building),
                      draw(painter, renderer, standing, unshadowed, building), shadowed, lit);

            // -- a building in the same place: the front of its section as far in front of the rock as it is
            // deep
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
            checkRoom("building", false, draw(painter, renderer, ahead, {}, {}, {}, concrete),
                      draw(painter, renderer, ahead, unshadowed, {}, {}, concrete), shadowed, lit);
            // and that building among the neighbouring tiles alone, in front of their rock and behind its
            // face
            const auto roundIt = [&](double frontZ) {
                auto tiles = at(frontZ);
                tiles.erase(tiles.begin() + 4); // the tile in the view
                return draw(painter, renderer, tiles, {}, {}, {}, concrete);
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
                const auto before = draw(painter, renderer, tiles, {}, {}, {}, first.buildings, first.cut);
                const auto kept = draw(painter, renderer, tiles, {}, {}, {}, then.buildings, then.cut);
                draw(painter, renderer, tiles, coarse, {}, {}, then.buildings, then.cut);
                if (kept == before) {
                    fail("nothing changes when " + what);
                } else if (kept != draw(painter, renderer, tiles, {}, {}, {}, then.buildings, then.cut)) {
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

            // -- that building in the sky's light: the level's own, and a night without a moon
            Appearance same, night;
            same.sky = SkyLight{.towards = sunlight(Perspective{})};
            night.sky = SkyLight{.direct = 0, .ambient = .35f, .ambientColour = {.5f, .64f, 1}};
            checkSky(draw(painter, renderer, ahead, {}, {}, {}, concrete),
                     draw(painter, renderer, ahead, same, {}, {}, concrete),
                     draw(painter, renderer, ahead, night, {}, {}, concrete), .35, {40, 120, 40, 88});

            // -- a room dug into that rock, over all of the tile in the view: its front at the nearest rock,
            // its rear wall 2.5 m behind it, so that most of the rock lies in front of that wall
            std::vector<TerrainQuad> around = quads;
            for (TerrainQuad& quad : around) {
                quad.frontZ = sceneData.zMin;
            }
            std::vector<TerrainQuad> dugOut = around;
            dugOut.erase(dugOut.begin() + 4); // the tile in the view, which the room covers
            const auto cave = room({-1, -1}, 18, 18, true);
            checkDugRoom(draw(painter, renderer, around, {}, cave),
                         draw(painter, renderer, dugOut, {}, cave));

            // -- a lamp above that room's roof, half a metre over it in the plane characters move in
            Lamp above;
            above.position = {5, .2};
            above.reachM = 8;
            above.strength = 8;
            Appearance lampLit, openLamp = unshadowed;
            lampLit.lamps = openLamp.lamps = {above};
            checkLampShadow("room", 12, draw(painter, renderer, standing, lampLit, building),
                            draw(painter, renderer, standing, {}, building),
                            draw(painter, renderer, standing, openLamp, building),
                            draw(painter, renderer, standing, unshadowed, building));
            const auto hallDark = draw(painter, renderer, ahead, {}, {}, {}, concrete);
            checkLampShadow("building", 21, draw(painter, renderer, ahead, lampLit, {}, {}, concrete),
                            hallDark, draw(painter, renderer, ahead, openLamp, {}, {}, concrete),
                            draw(painter, renderer, ahead, unshadowed, {}, {}, concrete));

            // -- that room with daylight: all of it everywhere, and dark inside (the light thrown about,
            // no sun), with and without a lamp in it
            Lamp inside;
            inside.position = {5, 3.5};
            inside.reachM = 6;
            inside.strength = 4;
            Appearance roomLamp;
            roomLamp.lamps = {inside};
            // in the building the same lamp lights the rear wall behind it, with nothing between them
            const double inHall = brightening(
                hallDark, draw(painter, renderer, ahead, roomLamp, {}, {}, concrete), 64, 44, 96, 80);
            std::cout << "lamp in a building: its rear wall " << inHall << " brighter\n";
            if (!(inHall > 20)) {
                fail("a lamp in a building does not light its rear wall");
            }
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
                    return draw(painter, renderer, ahead, as, {}, {}, concrete, {}, models);
                };
                checkModelOnBuilding(light, drawn(look, {}), drawn(look, {&instance, 1}), drawn(open, {}),
                                     drawn(open, {&instance, 1}), {34, 126, 26, 100});
            };
            onBuilding("in a low sun", lowSun, {6, 4.2}, 2);
            onBuilding("in a lamp's light", roomLamp, {5, 3.5}, 1);
            painter.releaseModel(uploaded);

            const auto darkInside = daylightOver({2, 8, 1.4, 5.6}, .4, 0);
            checkDaylight(draw(painter, renderer, standing, {}, building),
                          draw(painter, renderer, standing, {}, building, daylightOver({0, 0, 0, 0}, 1, 1)),
                          draw(painter, renderer, standing, {}, building, darkInside),
                          draw(painter, renderer, standing, roomLamp, building, darkInside));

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
                        ms.push_back(painter
                                         .draw({}, seen, hd, look, true,
                                               Backdrop{.behind = view,
                                                        .front = {},
                                                        .buildings = built,
                                                        .buildingMaterial = made})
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
