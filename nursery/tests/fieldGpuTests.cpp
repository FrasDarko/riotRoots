#include "prkos/platform/graphicsDevice.hpp"
#include "prkos/platform/window.hpp"
#include "prkos/render/field.hpp"
#include "prkos/render/grass.hpp"
#include <algorithm>
#include <iostream>

namespace {
namespace veg = prkos::vegetation;
using namespace prkos::platform;
void check(bool valid, const char* message) {
    if (!valid) {
        throw std::runtime_error(message);
    }
}
std::vector<Uint8> read(SDL_Renderer* renderer, SDL_Texture* texture) {
    checkSdl(SDL_SetRenderTarget(renderer, texture), "Select field");
    SdlOwner<SDL_Surface, SDL_DestroySurface> raw(SDL_RenderReadPixels(renderer, nullptr));
    checkSdl(SDL_SetRenderTarget(renderer, nullptr), "Restore window");
    checkSdl(bool(raw), "Read field");
    SdlOwner<SDL_Surface, SDL_DestroySurface> rgba(SDL_ConvertSurface(raw.get(), SDL_PIXELFORMAT_RGBA32));
    checkSdl(bool(rgba), "Convert field");
    std::vector<Uint8> pixels;
    for (int y = 0; y < rgba->h; ++y) {
        auto* row = static_cast<Uint8*>(rgba->pixels) + y * rgba->pitch;
        pixels.insert(pixels.end(), row, row + 4 * rgba->w);
    }
    return pixels;
}
void meadowGpu(GraphicsDevice& device) {
    using namespace prkos;
    paint::GrassRenderer renderer(device.gpu(), device.renderer(), assetRoot());
    std::array<paint::GrassObject, 2> objects;
    auto& p = objects[0].patch;
    p.style = grass::preset(1);
    p.surface.line = {{0, 0}, {9, 0}};
    p.bed.region = p.style.profile->defaults;
    p.bed.region->threshold = 0;
    p.rebuild();
    objects[0].atlas = std::make_shared<grass::Atlas>(grass::bake(p.style));
    objects[1] = objects[0];
    objects[1].y = -3;
    renderer.upload(objects);
    paint::GrassView view{1024, 420, 4, 0, 254, 0};
    view.wind = false;
    auto frame = [&] {
        renderer.draw(objects, view, false);
        return read(device.renderer(), renderer.draw(objects, view, true));
    };
    auto rest = frame();
    check(renderer.stats().shadowFallback, "Missing lattice must be neutral");
    const auto hash = p.mask.hash();
    std::array<paint::GrassContact, 2> feet{{{3.8f, 0, .69f, 4}, {4.2f, 0, .98f, -4}}};
    view.motion.advance(feet, .016, objects);
    auto crossed = frame();
    check(crossed != rest && renderer.stats().contacts == 2, "Opposed contacts missing");
    view.interaction = false;
    check(rest == frame(), "Interaction switch");
    view.interaction = true;
    for (auto& foot : feet)
        foot.y = -3;
    view.motion.advance(feet, .016, objects);
    check(rest == frame(), "Other storey bent grass");
    for (auto& foot : feet)
        foot.y = 0;
    view.motion.advance(feet, .02, objects);
    view.forced = 0;
    frame();
    view.forced = -1;
    check(frame() == crossed, "LOD lost contact");
    view.motion.advance({}, .61, objects);
    check(frame() == rest && p.mask.hash() == hash && !renderer.stats().uploads,
          "Contact changed static geometry");
    renderer.upload(objects, true);
    for (int i = 0; i < 5; ++i) {
        renderer.prepare(objects, view);
        frame();
        check(renderer.stats().uploads <= (256u << 10), "Meadow upload budget");
    }
    check(frame() == rest && !renderer.stats().uploads && renderer.stats().resident == 4,
          "Streaming changed settled image");
    check(renderer.stats().peak <= (64u << 20) && renderer.stats().cpuBytes <= (16u << 20),
          "Meadow resident budget");
    auto next = objects.front();
    auto erase = grass::stamp(11, {}, 7.95, .75);
    erase.erase = true;
    next.patch.append(erase);
    check(!renderer.stage(0, next, 1, 4096), "Partial revision should remain pending");
    renderer.cancelStage();
    check(frame() == rest, "Cancelled work replaced a valid revision");
    for (int i = 0; !renderer.stage(0, next); ++i)
        check(i < 30, "Update did not settle");
    objects[0] = std::move(next);
    for (int i = 0; i < 5; ++i) {
        renderer.prepare(objects, view);
        frame();
    }
    check(renderer.stats().uploads == 0, "Idle stream still uploads data");
}
void patchGpu(GraphicsDevice& device) {
    using namespace prkos;
    paint::GrassRenderer renderer(device.gpu(), device.renderer(), assetRoot());
    paint::GrassObject o;
    auto& p = o.patch;
    p.surface.line = {{0, 0}, {22, 0}};
    p.rebuild();
    o.atlas = std::make_shared<grass::Atlas>(grass::bake(p.style));
    std::array copies{o, o};
    renderer.upload(copies);
    auto shared = renderer.stats().bytes;
    renderer.upload({&o, 1});
    check(shared > grass::atlasBytes && shared == renderer.stats().bytes,
          "Missing or duplicated shared grass materials");
    paint::GrassView view{1024, 420, 8, 0, 320, 0};
    auto frame = [&] {
        auto* rear = renderer.draw({&o, 1}, view, false);
        auto* front = renderer.draw({&o, 1}, view, true);
        check(rear != front, "Reused grass layers");
        return read(device.renderer(), front);
    };
    auto blank = frame();
    check(renderer.stats().draws == 0, "Empty grass draw");
    auto pending = o;
    pending.patch.append(grass::stamp(1, {5, 1.3, 0, 0}, 8, .75));
    check(!renderer.stage(0, pending, 1, 4096), "Expected partial submission");
    renderer.cancelStage();
    check(frame() == blank, "Stale upload published");
    int calls = 0;
    while (!renderer.stage(0, pending, 1, 4096)) {
        check(++calls < 200, "Budget did not converge");
    }
    o = std::move(pending);
    check(calls > 1, "Upload ignored budget");
    view.wind = false;
    auto initial = frame();
    check(initial != blank && renderer.stats().pages == 2, "No patch at seam");
    // Only the foreground layer can obscure legs. Sample a 1.6 m stretch
    // centred on the page seam, from the ground to 25 cm up the shins.
    int softened = 0;
    for (int y = 0; y < 100; ++y) {
        for (int x = 0; x < view.width; ++x) {
            auto a = initial[(y * view.width + x) * 4 + 3];
            softened += a > 8 && a < 247;
        }
    }
    check(softened > 150, "No antialiased leaf contours");
    auto coverage = [&](const auto& pixels) {
        int opaque = 0;
        for (int y = 130; y < 210; ++y) {
            for (int x = 256; x < 768; ++x) {
                opaque += pixels[(y * view.width + x) * 4 + 3] > 127;
            }
        }
        return opaque / (512. * 80);
    };
    check(coverage(initial) > .90, "Visible gaps at shin height in the foreground");
    auto triangles = renderer.stats().triangles;
    auto revision = p.mask.revision;
    auto vertices = p.slices.at(0).strips[0][1].vertices;
    auto step = [&](float x, float y, float velocity, double dt) {
        paint::GrassContact foot{x, y, .69f, velocity};
        view.motion.advance({&foot, 1}, dt);
        return frame();
    };
    auto standing = step(8, 0, 0, .016);
    check(standing != initial && step(8, 0, 0, .1) == standing && coverage(standing) > .65,
          "Standing contact should hold the grass apart without clearing the foreground");
    auto bent = step(8, 0, 5, .02);
    check(bent != standing && renderer.stats().uploads == 0 && renderer.stats().triangles == triangles &&
              p.slices.at(0).strips[0][1].vertices == vertices,
          "Running should bend grass without rebuilding or uploading geometry");
    view.motion.advance({}, .016);
    auto release = frame();
    view.motion.advance({}, .27);
    auto relaxed = frame();
    check(release != initial && relaxed != release && relaxed != initial, "Abrupt grass recovery");
    view.motion.advance({}, .38);
    check(frame() == initial, "Grass did not return to its undisturbed state");
    check(step(8, -2, 0, .016) == initial, "Jump above grass disturbed it");
    view.motion = {};
    step(0, 0, 0, .016);
    check(step(16, 0, 5, .10) == initial, "Teleport left a path through grass");
    view.motion = {};
    view.wind = true;
    view.seconds = 10;
    auto moving = frame();
    check(initial != moving && renderer.stats().uploads == 0 &&
              p.slices.at(0).strips[0][1].vertices == vertices,
          "Shader wind changed CPU mesh or did not move tips");
    view.wind = false;
    check(initial == frame(), "Wind bypass");
    p.style.tipColor = 0xff5522;
    check(initial != frame() && renderer.stats().uploads == 0 && renderer.stats().triangles == triangles &&
              p.mask.revision == revision,
          "Uniform change rebuilt geometry");
    p.style.tipColor = grass::Style{}.tipColor;
    p.style.fanSpread = .85;
    p.style.tipDrop = .92;
    p.style.undergrowth = .65;
    o.atlas = std::make_shared<grass::Atlas>(grass::bake(p.style));
    renderer.update(0, o, false, true);
    auto arched = frame();
    check(arched != initial && arched != blank && renderer.stats().triangles == triangles &&
              p.mask.revision == revision,
          "Fan atlas failed or rebuilt the mesh");
    p.style = grass::Style{};
    o.atlas = std::make_shared<grass::Atlas>(grass::bake(p.style));
    renderer.update(0, o, false, true);
    check(initial == frame(), "Meadow changed after restoring crown parameters");
    o.x = 40;
    check(blank == frame() && renderer.stats().draws == 0, "Bounds ignored owner transform");
    o.x = 0;
    view.forced = 3;
    check(blank == frame() && renderer.stats().triangles == renderer.stats().baseTriangles,
          "Base LOD has cards");
    auto floor = [&] { return read(device.renderer(), renderer.draw({&o, 1}, view, false)); };
    auto painted = floor();
    check(painted != blank, "Missing ground cover");
    for (auto f : grass::parameters()) {
        if (f.cost == 'G') {
            double before = p.style.*f.field;
            p.style.*f.field = f.low;
            check(floor() != painted && renderer.stats().uploads == 0, f.key);
            p.style.*f.field = before;
        }
    }
    p.style.soilColor = 0xff00ff;
    check(floor() != painted, "Soil palette ignored");
    p.style.soilColor = grass::Style{}.soilColor;
    check(floor() == painted && p.mask.revision == revision && renderer.stats().uploads == 0,
          "Restoring ground cover changed the patch");
    // A filled rectangle ends one metre beyond the 8 m page seam. At 320 px/m
    // its right edge is x=832 and its projected depth covers about y=109..309.
    p = {};
    p.surface.line = {{0, 0}, {9, 0}};
    p.surface.halfSpan = .3125;
    auto bed = grass::stamp(1, {}, 0, 0);
    bed.polygon = true;
    bed.path = {{0, 0}, {9, 0}, {9, 1.5}, {0, 1.5}};
    p.bed.strokes.push_back(bed);
    for (bool fine : {false, true}) {
        p.bed.fine = fine;
        p.rebuild();
        renderer.update(0, o, true, false);
        auto base = floor();
        auto alpha = [&](int x, int y) { return base[(y * view.width + x) * 4 + 3]; };
        check(alpha(831, 210) < 8 && alpha(512, 308) < 8 && alpha(512, 110) < 8,
              "Ground cover ends in a visible hard line");
        check(alpha(511, 210) > 235 && alpha(512, 210) > 235, "Ground fades at an internal page seam");
        p.style.edgeBreakup = 0;
        base = floor();
        check(alpha(816, 210) > 5 && alpha(816, 210) < 125 && alpha(800, 210) > alpha(816, 210),
              "Ground cover lacks a gradual transition into the bed");
        p.style.edgeBreakup = grass::Style{}.edgeBreakup;
    }
    view.base = false;
    check(floor() == blank, "Ground cover ignored base switch");
    // At the same screen X and ground Y, only the row on the walk should
    // move. Isolate both outer rows so occlusion cannot hide a failure.
    view.forced = 0;
    for (double width : {.625, 4.}) {
        p = {};
        p.surface.line = {{0, 0}, {22, 0}};
        p.bed.depth = width;
        p.rebuild();
        double half = width * .5, offset = std::min(.5, half * .6);
        p.append(grass::stamp(1, {4, .14, 0, 0}, 8, half - offset));
        p.append(grass::stamp(2, {4, .14, 0, 0}, 8, half + offset));
        renderer.update(0, o, true, false);
        view.motion = {};
        auto front = frame();
        auto rear = read(device.renderer(), renderer.draw({&o, 1}, view, false));
        check(front != blank && rear != blank, "Missing grass outside the walk");
        check(front == step(8, 0, 5, .016), "Foot displaced foreground outside the walk");
        check(rear == read(device.renderer(), renderer.draw({&o, 1}, view, false)),
              "Foot displaced background outside the walk");
        p.append(grass::stamp(3, {4, .20, 0, 0}, 8, half));
        renderer.update(0, o, true, false);
        view.motion = {};
        auto centre = frame();
        check(centre != step(8, 0, 5, .016), "Foot missed grass on the walk");
    }
}
int run() {
    VideoSession video;
    Window window({.title = "Nursery field tests", .hidden = true});
    GraphicsDevice device(window.handle(), true);
    if (!device.gpu()) {
        return 77;
    }
    patchGpu(device);
    meadowGpu(device);
    prkos::paint::FieldRenderer renderer(device.gpu(), device.renderer(), assetRoot());
    veg::Library library;
    auto field = veg::plantField(library, veg::meadow(true));
    renderer.upload(library, field);
    auto bytes = renderer.stats().staticBytes;
    veg::View view;
    view.width = 1000;
    view.height = 160;
    view.scale = 10;
    view.soil = false;
    view.frame.wind = 0;
    auto pixels = [&] { return read(device.renderer(), renderer.draw(field, view)); };
    view.frame.growth = 0;
    auto empty = pixels();
    check(renderer.stats().draws == 0 &&
              std::all_of(empty.begin(), empty.end(), [](auto p) { return p == 0; }),
          "Hidden field");
    view.frame.growth = 1;
    for (auto mode : {veg::Grass::Blades, veg::Grass::Tufts, veg::Grass::Strip}) {
        view.grass = mode;
        auto grown = pixels();
        check(grown != empty && renderer.stats().draws == 1, "Grass batch");
        check(renderer.stats().triangles == (mode == veg::Grass::Blades  ? 30000u
                                             : mode == veg::Grass::Tufts ? 10000u
                                                                         : 1600u),
              "Triangle budget");
    }
    view.scale = 150;
    view.centre.x = 48;
    auto rest = pixels();
    view.contacts[0] = {{48, 0}, 1, .9, veg::Plane::Front};
    check(rest == pixels(), "Touch crossed planes");
    view.contacts[0].plane = veg::Plane::Ground;
    check(rest != pixels() && renderer.stats().staticBytes == bytes, "Touch in still air");
    view.contacts = {};
    view.frame.wind = 1;
    view.frame.seconds = .627;
    check(rest != pixels(), "Missing wind");
    view.soil = true;
    view.moss = false;
    auto bare = pixels();
    view.moss = true;
    check(bare != pixels(), "Missing moss");
    library = veg::makeLibrary(std::array<veg::Species, 1>{});
    field = veg::plantField(library, veg::meadow());
    renderer.upload(library, field);
    view.height = 640;
    view.flowers = false;
    auto grass = pixels();
    view.flowers = true;
    check(grass != pixels(), "Missing flower instances");
    // At 80 px both meshes are legal, depending on which way the camera was zooming.
    // Compare their silhouettes without changing the camera, growth or wind.
    auto ground = veg::meadow(true);
    ground.front().flowers = true;
    field = veg::plantField(library, ground);
    renderer.upload(library, field);
    view.soil = false;
    view.grassEnabled = false;
    view.layers = false;
    view.scale = 80 / field.flowerHeights.front();
    view.height = 200;
    view.centre = {50, -.6};
    for (double growth : {.5, 1.}) {
        view.frame.growth = growth;
        view.detailed[1] = {true};
        auto full = pixels();
        const auto triangles = renderer.stats().triangles;
        view.detailed[1] = {false};
        auto reduced = pixels();
        check(renderer.stats().triangles < triangles, "Did not switch flower detail");
        size_t common = 0, either = 0;
        for (size_t i = 3; i < full.size(); i += 4) {
            common += full[i] && reduced[i];
            either += full[i] || reduced[i];
        }
        std::cout << "Flower silhouette overlap at growth " << growth << ": " << common << "/" << either
                  << '\n';
        check(either && common >= .8 * either, "Flower silhouette changed at the zoom threshold");
    }
    view.width = 1000;
    view.height = 160;
    view.scale = 2;
    view.centre = {50, 0};
    view.frame.growth = 1;
    view.flowerDetail = veg::FlowerDetail::Coverage;
    auto band = pixels();
    check(renderer.stats().triangles == 2 * field.bands.size(), "Expected two triangles per flower band");
    view.flowers = false;
    check(pixels() != band, "No visible coverage");
    return 0;
}
} // namespace
int main() {
    try {
        return run();
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
