// engine.render.aether-gpu: Aether's passes on the GPU against the CPU reference, stage by stage.
//
//     aether_gpu_tests <staged assets> <Aether fixtures>
//
// Skipped (77) where there is no GPU device. Software Vulkan drivers (lavapipe) are accepted, so a machine
// without a GPU runs it too: VK_DRIVER_FILES=/usr/share/vulkan/icd.d/lvp_icd.json picks lavapipe.
#include "prkos/aether/library.hpp"
#include "prkos/aether/medium.hpp"
#include "prkos/aether/quality.hpp"
#include "prkos/aether/reference.hpp"
#include "prkos/aether/system.hpp"
#include "prkos/render/aetherGpu.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace prkos;
using namespace prkos::aether;
namespace fs = std::filesystem;

void require(bool condition, const std::string& message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

/// Sum |a - b| over the sum |b|: the share by which a picture differs, 0 when equal.
template <class T, class Mag> double relativeL1(const Grid<T>& a, const Grid<T>& b, Mag magnitude) {
    require(a.size == b.size, "the images have different sizes");
    double diff = 0, total = 0;
    for (std::size_t k = 0; k < a.cells.size(); ++k) {
        diff += magnitude(a.cells[k], b.cells[k]);
        total += magnitude(b.cells[k], decltype(b.cells[k]){});
    }
    return total > 0 ? diff / total : diff;
}
double rgbDiff(const Rgb& a, const Rgb& b) {
    return std::abs(a.r - b.r) + std::abs(a.g - b.g) + std::abs(a.b - b.b);
}
double paintDiff(const Paint& a, const Paint& b) {
    return std::abs(a.colour.r - b.colour.r) + std::abs(a.colour.g - b.colour.g) +
           std::abs(a.colour.b - b.colour.b) + std::abs(a.colour.a - b.colour.a);
}
double maxAbs(const Grid<float>& a, const Grid<float>& b) {
    double m = 0;
    for (std::size_t k = 0; k < a.cells.size(); ++k) {
        m = std::max(m, double(std::abs(a.cells[k] - b.cells[k])));
    }
    return m;
}
Rgb totalOf(const Grid<Rgb>& g) {
    Rgb t{};
    for (const Rgb& c : g.cells) {
        t += c;
    }
    return t;
}
std::string percent(double share) {
    return std::to_string(share * 100) + " %";
}

/// A wall across the plane at x = 8 with three slits, as a light mask of 5 cm cells.
struct Wall {
    std::vector<float> values;
    CoverageMask mask;
    Wall(PlaneRect area, bool slits) {
        const GridSize size{int(area.width() / .05), int(area.height() / .05)};
        values.assign(size.cells(), 0.f);
        mask.map = {area, size};
        for (int j = 0; j < size.height; ++j) {
            for (int i = 0; i < size.width; ++i) {
                const WorldPoint p = mask.map.cellCentre(i, j);
                const bool inWall = std::abs(p.x - 8) < .2;
                const bool open = slits && (std::abs(p.y - 2.5) < .15 || std::abs(p.y - 4.5) < .15 ||
                                            std::abs(p.y - 6.5) < .15);
                values[std::size_t(j) * std::size_t(size.width) + std::size_t(i)] =
                    inWall && !open ? 1.f : 0.f;
            }
        }
        mask.values = values;
    }
};

struct Bench {
    SDL_GPUDevice* device = nullptr;
    render::AetherGpu* gpu = nullptr;
};

/// The transfer of one source past a wall with three slits: emission, transmittance, coverage, the light
/// and the output, each against the CPU's.
void transfer(Bench& bench) {
    const TargetPlan plan = planTargets({.profile = Profile::Low}, {160, 90}, {0, 0, 16, 9}, .5);
    require(plan.transferOn, "the plan has no transfer");
    Medium fog;
    fog.configure({.wind = {0, 0}, .swirl = 0, .atmosphere = .6});
    FrameProducts products;
    LightSource lamp;
    lamp.id = 1;
    lamp.position = {12, 4.5};
    lamp.radius = .2;
    lamp.colour = {1, .8f, .6f};
    lamp.intensity = 20;
    products.sources.push_back(lamp);
    LightSource bar = lamp;
    bar.id = 2;
    bar.shape = SourceShape::Segment;
    bar.position = {3, 1};
    bar.to = {5, 1.5};
    bar.radius = .05;
    bar.intensity = 6;
    products.sources.push_back(bar);
    const Wall wall({-1, -1, 17, 10}, true);
    Obstacles obstacles;
    obstacles.sun = wall.mask;
    obstacles.sky = wall.mask;
    obstacles.sunlight = {.4f, .3f, .2f};
    obstacles.light = wall.mask;
    ReferenceSettings settings;
    settings.keepViews = true;
    const ReferenceFrame cpu = renderReference(plan, products, obstacles, &fog, settings);
    const render::AetherGpuFrame gpu =
        bench.gpu->render(plan, products, obstacles, &fog, settings, {.keepViews = true});
    require(gpu.ok, "the GPU frame failed: " + gpu.error);
    require(gpu.reference.transferRan, "the GPU did not run the transfer");

    const Rgb ce = totalOf(cpu.transfer.image.emission), ge = totalOf(gpu.reference.transfer.image.emission);
    require(std::abs(ge.r - ce.r) <= .01 * ce.r,
            "emitted power differs: GPU " + std::to_string(ge.r) + ", CPU " + std::to_string(ce.r));
    const double emissionL1 =
        relativeL1(gpu.reference.transfer.image.emission, cpu.transfer.image.emission, rgbDiff);
    require(emissionL1 < .02, "the emission is spread differently: " + percent(emissionL1));
    const double coverage = maxAbs(gpu.reference.transfer.coverage, cpu.transfer.coverage);
    require(coverage <= 2.5 / 255, "coverage differs by " + std::to_string(coverage));
    const double through =
        maxAbs(gpu.reference.transfer.image.transmittance, cpu.transfer.image.transmittance);
    require(through <= .01, "transmittance differs by " + std::to_string(through));
    const double light = relativeL1(gpu.reference.light, cpu.light, rgbDiff);
    require(light < .03, "the light differs by " + percent(light));
    // Behind the wall's solid part, between the slits, as dark on the GPU as on the CPU.
    const WorldPoint shade = plan.light.map.toCells({7.4, 3.5});
    const float g = gpu.reference.light.at(int(shade.x), int(shade.y)).r;
    const float c = cpu.light.at(int(shade.x), int(shade.y)).r;
    const float open =
        cpu.light.at(int(plan.light.map.toCells({7.4, 4.5}).x), int(plan.light.map.toCells({7.4, 4.5}).y)).r;
    require(std::abs(g - c) <= .05f * open + 1e-4f,
            "the shade behind the wall differs: GPU " + std::to_string(g) + ", CPU " + std::to_string(c));
    const double film = relativeL1(gpu.reference.film, cpu.film, paintDiff);
    require(film < .03, "the film differs by " + percent(film));
    const double output = relativeL1(gpu.reference.output, cpu.output, paintDiff);
    require(output < .03, "the output differs by " + percent(output));
    std::cout << "transfer: emission " << percent(emissionL1) << ", light " << percent(light) << ", film "
              << percent(film) << ", output " << percent(output) << '\n';
}

/// The incoming radiance is much smaller than the source before resolve divides by the cell width.
/// Test dim and bright sources separately so an intense flash cannot hide the loss of a faint glow.
void lightRange(Bench& bench) {
    // The odd last column has a black sibling at multiple levels. Exercise it with the bright source.
    const auto plan = planTargets({.transferLimit = {151, 151}}, {256, 144}, {0, 0, 16, 9}, 1);
    const auto& grid = plan.light.map;
    require(plan.transferOn && grid.size.width == 151, "missing partial cascade");
    Medium fog;
    fog.configure({.wind = {0, 0}, .swirl = 0, .atmosphere = .08});
    ReferenceSettings settings;
    settings.keepViews = true;
    for (double intensity : {.01, 1000.}) {
        FrameProducts products;
        const auto position = intensity < 1 ? WorldPoint{6, 4} : grid.cellCentre(grid.size.width - 1, 23);
        products.sources.push_back(
            {.position = position, .radius = .25, .colour = {1, .6f, .3f}, .intensity = intensity});
        const auto cpu = renderReference(plan, products, {}, &fog, settings);
        const auto gpu = bench.gpu->render(plan, products, {}, &fog, settings, {.keepViews = true});
        require(gpu.ok && gpu.reference.transferRan, "light range transfer failed: " + gpu.error);
        const double light = relativeL1(gpu.reference.light, cpu.light, rgbDiff);
        std::cout << "source " << intensity << " light difference " << percent(light) << '\n';
        require(totalOf(cpu.light).r > 0 && light < .03,
                "light outside the tolerance at intensity " + std::to_string(intensity));
    }
}

/// Playback can reuse the transfer across draws, including a direct shadow, only while its inputs match.
void playback(Bench& bench) {
    const PlaneRect area{0, 0, 16, 9};
    Budget budget{.profile = Profile::Low};
    budget.transferLimit = {96, 63};
    const TargetPlan plan = planTargets(budget, {160, 90}, area, .5);
    Medium fog({.wind = {0, 0}, .swirl = 0, .atmosphere = .6});
    fog.place(area, {64, 36}, {32, 18}, false);
    FrameProducts products;
    LightSource lamp;
    lamp.position = {12, 4.5};
    lamp.intensity = 30;
    products.sources.push_back(lamp);
    Wall wall({-1, -1, 17, 10}, false);
    Obstacles obstacles;
    obstacles.light = wall.mask;
    render::AetherGpuOptions options{.reuseLighting = true, .shadows = prkos::aether::ShadowMethod::Local};
    const auto draw = [&] {
        auto f = bench.gpu->render(plan, products, obstacles, &fog, {}, options);
        require(f.ok, "playback failed: " + f.error);
        return f;
    };
    const auto blocked = draw();
    const auto same = draw();
    require(blocked.shadows == prkos::aether::ShadowMethod::Local && !blocked.lightingReused &&
                same.lightingReused && same.maskUploadBytes == 0 && blocked.maskUploadBytes > 0 &&
                relativeL1(same.reference.output, blocked.reference.output, paintDiff) == 0,
            "an unchanged shadow must survive the next frame exactly");
    std::fill(wall.values.begin(), wall.values.end(), 0.f);
    const auto open = draw();
    const auto red = [](const auto& f) { return f.reference.output.at(65, 45).colour.r; };
    std::cout << "playback at receiver: blocked " << red(blocked) << ", open " << red(open)
              << ", reused after removing wall " << open.lightingReused << ", at source "
              << open.reference.output.at(120, 45).colour.r << '\n';
    require(!open.lightingReused && open.maskUploadBytes > 0 &&
                open.maskUploadBytes < blocked.maskUploadBytes && red(open) > red(blocked) + .001f,
            "opening the same wall mask in place must remove its shadow");
    wall.values.front() = wall.values.back() = 1.f;
    wall.values[wall.values.size() / 2 + std::size_t(wall.mask.map.size.width) / 2] = .75f;
    const auto partial = draw();
    options.reuseLighting = false;
    const auto fresh = draw();
    require(partial.maskUploadBytes == 3 && fresh.maskUploadBytes == blocked.maskUploadBytes &&
                relativeL1(partial.reference.output, fresh.reference.output, paintDiff) == 0,
            "disjoint mask updates must match a fresh padded texture");
    std::fill(wall.values.begin(), wall.values.end(), 0.f);
    options.reuseLighting = true;
    require(draw().maskUploadBytes == blocked.maskUploadBytes, "reinitialize after uncached drawing");
    products.sources.front().directional = true;
    products.sources.front().apertureRad = .8;
    const auto beam = draw();
    require(!beam.lightingReused && red(beam) < red(open), "the cone points away from the receiver");
    products.sources.front().directionRad = 3.141592653589793;
    const auto rotated = draw();
    require(!rotated.lightingReused && red(rotated) > red(beam), "turning the lamp must move the beam");
    products.sources.front().directional = false;
    FieldSplat spark;
    spark.centre = {6.5, 4.5};
    spark.emission = {1, .5f, .25f};
    products.splats.push_back(spark);
    require(draw().fallback, "a luminous particle needs the full transfer");
    options.shadows = ShadowMethod::Automatic;
    require(draw().shadows == ShadowMethod::Rhrc, "automatic transfer includes the luminous particle");
    products.splats.clear();
    const auto restored = draw();
    require(restored.shadows == ShadowMethod::Local && !restored.lightingReused &&
                relativeL1(restored.reference.output, open.reference.output, paintDiff) < .001,
            "automatic transfer switches back to the original disc light when the spark dies");
    options.shadows = ShadowMethod::Local;
    products.sources.resize(5, lamp);
    require(draw().fallback, "the fifth lamp must not be dropped");
    products.sources.resize(1);
    products.sources.front().shape = SourceShape::Segment;
    products.sources.front().to = {13, 4.5};
    const auto full = draw();
    const auto reused = draw();
    require(full.shadows == prkos::aether::ShadowMethod::Rhrc && !full.lightingReused &&
                reused.lightingReused &&
                relativeL1(reused.reference.output, full.reference.output, paintDiff) == 0,
            "a segment must use the full transfer and still allow reuse");
    options.temporal = true;
    require(!draw().temporalApplied, "first temporal frame has no history");
    products.sources.front().intensity *= 1.05;
    const auto blended = draw();
    require(blended.temporalApplied && !blended.lightingReused, "small changes can use history");
    const auto settled = draw();
    require(settled.lightingReused && !settled.temporalApplied &&
                relativeL1(blended.reference.output, settled.reference.output, paintDiff) > 0,
            "stationary frames return to the exact transfer");
    options.cameraCut = true;
    products.sources.front().intensity *= 1.01;
    require(!draw().temporalApplied, "camera cut resets history");
    options.cameraCut = false;
    products.sources.front().id = 1ull << 63;
    require(!draw().temporalApplied, "explosion bypasses history");
    products.sources.front().id = 0;
    require(!draw().temporalApplied, "explosion cannot leave a trail");
    options.temporal = false;
    options.keepViews = true;
    require(!draw().lightingReused, "diagnostics need a fresh transfer");
    options.keepViews = false;
    const DensitySplat puff{{6.5, 4.5}, 1, 1};
    fog.step(.1, .1, {}, {&puff, 1}, {});
    require(fog.hasSmoke() && !draw().lightingReused && !draw().lightingReused,
            "dynamic smoke needs a fresh transfer");
    products.sources.clear();
    const auto ambient = draw();
    require(!ambient.reference.transferRan && red(ambient) > 0, "source-free fog still needs its film");
}

// A 10 cm opening is smaller than one transfer cell. Its projected width is still visible
// at the output, including through a rotated box, and is independent of the transfer limit.
void pixelShadows(Bench& bench) {
    const PlaneRect area{0, 0, 16, 9};
    Medium fog({.wind = {0, 0}, .swirl = 0, .atmosphere = .3});
    fog.place(area, {64, 36}, {32, 18}, false);
    FrameProducts products;
    products.sources.push_back({.position = {3, 4.5}, .radius = .02, .intensity = 20});
    std::array boxes{render::AetherShadowBox{{8, 2.2}, {.2, 2.25}},
                     render::AetherShadowBox{{8, 6.8}, {2.25, .2}, {0, 1}}};
    render::AetherGpuOptions options{.reuseLighting = true,
                                     .shadows = prkos::aether::ShadowMethod::Local,
                                     .shadowBoxes = std::span(boxes)};
    ReferenceSettings settings;
    settings.look.ambient = {};
    settings.look.sigmaPlane = 0;
    const auto draw = [&](GridSize limit) {
        const auto plan =
            planTargets({.profile = Profile::Low, .transferLimit = limit}, {640, 360}, area, .5);
        auto f = bench.gpu->render(plan, products, {}, &fog, settings, options);
        require(f.ok, "film lighting failed: " + f.error);
        return f;
    };
    const auto coarse = draw({96, 63});
    const auto fine = draw({256, 168});
    require(coarse.pixelShadows && fine.pixelShadows &&
                relativeL1(coarse.reference.output, fine.reference.output, paintDiff) == 0,
            "a transfer cell changed the shape of the slit");
    const auto& picture = coarse.reference.output;
    const auto width = [&](int x) {
        const float peak = picture.at(x, 180).colour.r;
        require(peak > .01f, "the opening was lost");
        int lit = 0;
        for (int y = 0; y < picture.size.height; ++y) {
            lit += picture.at(x, y).colour.r > .5f * peak;
        }
        return lit;
    };
    // At x=8.5 and x=15 the expected widths are 4.2 and 9.2 pixels (far edge x=8.2).
    require(std::abs(width(340) - 4) <= 1 && std::abs(width(600) - 9) <= 1,
            "the projected slit did not widen with distance");
    require(picture.at(240, 150).colour.r > .01f && picture.at(600, 150).colour.r == 0,
            "the wall should block only the far side");
    boxes[0].halfSize.y += .2;
    require(draw({96, 63}).reference.output.at(600, 180).colour.r == 0,
            "the shadow did not follow the moving wall");
    products.sources.front().directional = true;
    require(!draw({96, 63}).pixelShadows, "a directional housing needs the grid");
    products.sources.front().directional = false;
    const DensitySplat puff{{6.5, 4.5}, 1, 1};
    fog.step(.1, .1, {}, {&puff, 1}, {});
    require(!draw({96, 63}).pixelShadows, "dynamic smoke needs spatially varying extinction");
}

/// A directional source in its housing, its own body drawn over it: light leaves through the aperture only.
void housing(Bench& bench) {
    const TargetPlan plan = planTargets({.profile = Profile::Low}, {160, 90}, {0, 0, 16, 9}, .5);
    Medium fog;
    fog.configure({.wind = {0, 0}, .swirl = 0, .atmosphere = .4});
    FrameProducts products;
    LightSource lamp;
    lamp.position = {8, 4.5};
    lamp.radius = .05;
    lamp.intensity = 10;
    lamp.directional = true;
    lamp.apertureRad = .7;
    lamp.housingM = .3;
    products.sources.push_back(lamp);
    // The lamp's body as a mask: it must not close the opening.
    std::vector<float> body;
    CoverageMask mask;
    mask.map = {{7, 3.5, 9, 5.5}, {40, 40}};
    body.assign(1600, 0.f);
    for (int j = 0; j < 40; ++j) {
        for (int i = 0; i < 40; ++i) {
            const WorldPoint p = mask.map.cellCentre(i, j);
            body[std::size_t(j) * 40 + std::size_t(i)] =
                std::abs(p.x - 8) < .2 && std::abs(p.y - 4.5) < .2 ? 1.f : 0.f;
        }
    }
    mask.values = body;
    Obstacles obstacles;
    obstacles.light = mask;
    ReferenceSettings settings;
    settings.keepViews = true;
    const ReferenceFrame cpu = renderReference(plan, products, obstacles, &fog, settings);
    const render::AetherGpuFrame gpu =
        bench.gpu->render(plan, products, obstacles, &fog, settings, {.keepViews = true});
    require(gpu.ok, "the GPU frame failed: " + gpu.error);
    const WorldPoint core = plan.light.map.toCells(lamp.position);
    const int ci = int(core.x), cj = int(core.y);
    const float ahead = gpu.reference.light.at(ci + 20, cj).r, behind = gpu.reference.light.at(ci - 20, cj).r;
    require(ahead > 0, "no light left through the aperture on the GPU");
    require(behind <= 2e-3f * ahead,
            "light left the housing backwards on the GPU: " + std::to_string(behind / ahead));
    const double light = relativeL1(gpu.reference.light, cpu.light, rgbDiff);
    require(light < .03, "the light differs by " + percent(light));
    const double film = relativeL1(gpu.reference.output, cpu.output, paintDiff);
    require(film < .03, "the fog close to the lamp differs by " + percent(film));
    std::cout << "housing: light " << percent(light) << ", film " << percent(film) << ", behind/ahead "
              << behind / ahead << '\n';
}

/// Real effects: an explosion's flash with its smoke in the medium and a lamp with its beam, sprites in
/// layers and groups, the front mask cutting them; the output against the CPU's, and the times.
void frame(Bench& bench, const fs::path& fixtures) {
    EffectLibrary library;
    require(library.stageFile(fixtures / "valid/explosion.json").accepted, "explosion.json was refused");
    require(library.stageFile(fixtures / "valid/lamp.json").accepted, "lamp.json was refused");
    EffectSystem effects(library, {.stepSeconds = 1. / 60, .maxSteps = 4});
    FrameContext f;
    f.current.viewport = {1920, 1080, 1920, 1080};
    f.previous = f.current;
    f.output = {480, 270};
    effects.beginFrame(f, {});
    effects.start(effects.create("explosion", {.position = {1, 0}}, 12));
    effects.start(effects.create("lamp", {.position = {-4, 1}, .rotationRad = -.3}, 7));
    const Wall wall({-9, -5, 9, 5}, true);
    std::vector<float> frontValues(wall.values.size(), 0.f);
    CoverageMask front = wall.mask;
    for (int j = 0; j < front.map.size.height; ++j) {
        for (int i = 0; i < front.map.size.width; ++i) {
            const WorldPoint p = front.map.cellCentre(i, j);
            frontValues[std::size_t(j) * std::size_t(front.map.size.width) + std::size_t(i)] =
                std::hypot(p.x - 2.5, p.y - 1) < .8 ? 1.f : 0.f;
        }
    }
    front.values = frontValues;
    FrameInputs inputs;
    inputs.obstacles.light = wall.mask;
    inputs.obstacles.collision = wall.mask;
    inputs.obstacles.front = front;
    for (int n = 1; n <= 12; ++n) {
        f.frame = std::uint64_t(n);
        f.elapsedSeconds = 1. / 60;
        effects.beginFrame(f, inputs);
    }
    f.frame = 13;
    f.elapsedSeconds = 0;
    f.paused = true;
    const FrameProducts& products = effects.beginFrame(f, inputs);
    require(!products.sprites.empty() && !products.splats.empty(), "the effects drew nothing to compare");
    for (const Profile profile : {Profile::Low, Profile::Medium}) {
        const TargetPlan plan = planTargets({.profile = profile}, {480, 270}, products.visible, 2);
        ReferenceSettings settings;
        const ReferenceFrame cpu =
            renderReference(plan, products, inputs.obstacles, &effects.medium(), settings);
        const render::AetherGpuFrame gpu = bench.gpu->render(
            plan, products, inputs.obstacles, &effects.medium(), settings, {.timePasses = true});
        require(gpu.ok, "the GPU frame failed: " + gpu.error);
        const double output = relativeL1(gpu.reference.output, cpu.output, paintDiff);
        require(output < .05,
                std::string(profileName(profile)) + ": the output differs by " + percent(output));
        // Times: every planned pass that runs is measured once, in the plan's order.
        require(gpu.frameMs > 0 && gpu.passes.size() >= 4, "the passes were not timed");
        std::string list;
        for (const render::AetherPassTime& p : gpu.passes) {
            require(p.ms >= 0, "a negative time for " + p.name);
            list += " " + p.name + " " + std::to_string(p.ms).substr(0, 5);
        }
        require(gpu.passes[1].name == "splats" && gpu.passes.back().name == "layers",
                "the passes are not in the plan's order:" + list);
        std::cout << profileName(profile) << ": output " << percent(output) << ", frame " << gpu.frameMs
                  << " ms;" << list << '\n';
    }
}

/// A soft ribbon with a gentle and a sharp bend, fading along its way, as the CPU draws it.
void softRibbon(Bench& bench) {
    EffectLibrary library;
    require(library
                .stage(R"({
        "schema":"prkos.aether.effect/1","id":"streak","emitters":[
        {"id":"line","shape":{"kind":"segment","offset":[-2,0],"to":[2,0]},
         "particle":{"colourOverLife":[[0,[1,0.6,0.2]],[1,[1,0.6,0.2]]],
                     "emissionOverLife":[[0,5],[1,5]]},
         "render":{"kind":"beam","blend":"additive","width":0.8,"softness":1}}]})",
                       "streak")
                .accepted,
            "the streak was refused");
    library.commit();
    EffectSystem effects(library, {.stepSeconds = 1. / 60});
    FrameContext f;
    f.current.viewport = {1920, 1080, 1920, 1080};
    f.previous = f.current;
    f.output = {480, 270};
    f.frame = 1;
    f.elapsedSeconds = 1. / 60;
    const Handle streak = effects.create("streak", {}, 1);
    effects.start(streak);
    const std::vector<WorldPoint> line{{-5, -1}, {-1, 0}, {2, 2}, {2.5, -2}, {5, -1}};
    const std::vector<float> fades{0, 1, .8f, .6f, 0};
    effects.setPolyline(streak, "line", line, fades);
    const FrameProducts& products = effects.beginFrame(f, {});
    require(products.ribbons.size() == 1, "the ribbon is missing");
    const TargetPlan plan = planTargets({.profile = Profile::Medium}, {480, 270}, products.visible, 2);
    const ReferenceSettings settings;
    const ReferenceFrame cpu = renderReference(plan, products, {}, nullptr, settings);
    const render::AetherGpuFrame gpu = bench.gpu->render(plan, products, {}, nullptr, settings, {});
    require(gpu.ok, "the GPU frame failed: " + gpu.error);
    const double output = relativeL1(gpu.reference.output, cpu.output, paintDiff);
    require(output < .03, "a soft ribbon differs by " + percent(output));
    std::cout << "soft ribbon: output " << percent(output) << '\n';
}

/// Fog off: no splats, no transfer, the elements alone, as on the CPU; and an empty frame is transparent.
void without(Bench& bench) {
    const TargetPlan plan = planTargets({.profile = Profile::Low}, {64, 36}, {0, 0, 16, 9}, .5);
    FrameProducts products;
    SpriteInstance dot;
    dot.position = {4, 4.5};
    dot.size = {2, 2};
    dot.colour = {.5f, .25f, .125f, 1};
    dot.layer = Layer::Front;
    products.sprites.push_back(dot);
    ReferenceSettings none;
    none.fog = FogMode::None;
    const ReferenceFrame cpu = renderReference(plan, products, {}, nullptr, none);
    const render::AetherGpuFrame gpu = bench.gpu->render(plan, products, {}, nullptr, none);
    require(gpu.ok && !gpu.reference.transferRan, "fog off still ran the transfer");
    const double output = relativeL1(gpu.reference.output, cpu.output, paintDiff);
    require(output < .02, "the dot differs by " + percent(output));
    const render::AetherGpuFrame empty = bench.gpu->render(plan, {}, {}, nullptr, none);
    for (const Paint& p : empty.reference.output.cells) {
        require(p.colour.a == 0 && p.colour.r == 0, "an empty frame is not transparent");
    }
}
/// A display-space mask must never cut Front sprites. The rest of the film, including the two
/// halves around Inside sprites, stays exactly as it was before adding the foreground.
void splitOverlay(Bench& bench) {
    auto* device = bench.device;
    const auto plan = planTargets({.profile = Profile::Low}, {128, 72}, {0, 0, 16, 9}, .5);
    const auto [w, h] = plan.composite.map.size;
    SDL_GPUTextureCreateInfo info{};
    info.type = SDL_GPU_TEXTURETYPE_2D;
    info.format = SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT;
    info.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
    info.width = Uint32(w);
    info.height = Uint32(h);
    info.layer_count_or_depth = info.num_levels = 1;
    auto release = [device](SDL_GPUTexture* t) { SDL_ReleaseGPUTexture(device, t); };
    using Texture = std::unique_ptr<SDL_GPUTexture, decltype(release)>;
    Texture rear(SDL_CreateGPUTexture(device, &info), release),
        front(SDL_CreateGPUTexture(device, &info), release);
    require(rear && front, "overlay targets");
    const auto read = [&](SDL_GPUTexture* texture) {
        SDL_GPUTransferBufferCreateInfo buffer{};
        buffer.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD;
        buffer.size = Uint32(w * h * 8);
        auto* transfer = SDL_CreateGPUTransferBuffer(device, &buffer);
        require(transfer, "foreground readback");
        SDL_GPUTextureTransferInfo to{transfer, 0, Uint32(w), Uint32(h)};
        SDL_GPUTextureRegion from{texture, 0, 0, 0, 0, 0, Uint32(w), Uint32(h), 1};
        auto* cmd = SDL_AcquireGPUCommandBuffer(device);
        require(cmd, "foreground command");
        auto* copy = SDL_BeginGPUCopyPass(cmd);
        SDL_DownloadFromGPUTexture(copy, &from, &to);
        SDL_EndGPUCopyPass(copy);
        require(SDL_SubmitGPUCommandBuffer(cmd) && SDL_WaitForGPUIdle(device), "read foreground");
        auto* values = static_cast<const Uint16*>(SDL_MapGPUTransferBuffer(device, transfer, false));
        require(values, "map foreground");
        std::vector<Uint16> value(values, values + w * h * 4);
        SDL_UnmapGPUTransferBuffer(device, transfer);
        SDL_ReleaseGPUTransferBuffer(device, transfer);
        return value;
    };
    FrameProducts products;
    SpriteInstance dot;
    dot.position = {8, 4.5};
    dot.size = {2, 2};
    dot.colour = {.4f, .1f, 0, .5f};
    dot.layer = Layer::Inside;
    products.sprites.push_back(dot);
    Medium fog({.atmosphere = .3});
    ReferenceSettings settings;
    settings.fog = FogMode::Transfer;
    const auto baseline = bench.gpu->render(plan, products, {}, &fog, settings);
    require(baseline.ok, "rear reference");
    render::AetherGpuOptions options;
    options.display.target = rear.get();
    options.display.overlay = true;
    options.display.directOverlay = true;
    options.display.foreground = front.get();
    dot.layer = Layer::Front;
    products.sprites.push_back(dot);
    const auto both = bench.gpu->render(plan, products, {}, &fog, settings, options);
    const auto centreAlpha = std::size_t((h / 2 * w + w / 2) * 4 + 3);
    const auto expectedRear = read(rear.get()), expectedFront = read(front.get());
    require(both.ok && relativeL1(both.reference.output, baseline.reference.output, paintDiff) == 0 &&
                expectedFront[centreAlpha] != 0,
            "foreground changed or disappeared into the rear");
    options.readBack = false;
    const auto direct = bench.gpu->render(plan, products, {}, &fog, settings, options);
    require(direct.ok && direct.residentBytes < both.residentBytes && read(rear.get()) == expectedRear &&
                read(front.get()) == expectedFront,
            "the direct overlay must reproduce both layers without private output textures");
    // Give only the rear sprite a wall at x = 8. The same dot in the optical
    // layer must still cover the whole disc, including its half behind the wall.
    auto boundary = std::make_shared<BlastBoundary>();
    boundary->origin = dot.position;
    for (std::size_t i = 0; i < boundary->distances.size(); ++i)
        boundary->distances[i] =
            i < boundary->distances.size() / 4 || i >= 3 * boundary->distances.size() / 4 ? 0.f : 2.f;
    products.sprites.front().boundary = boundary;
    const auto clipped = bench.gpu->render(plan, products, {}, &fog, settings, options);
    const auto actualRear = read(rear.get());
    // The reduced sharp target is linearly filtered into the composite. Sample
    // either side beyond that one-pixel transition and check the edge between them.
    const std::size_t left = centreAlpha - 8, right = centreAlpha + 4;
    require(clipped.ok && read(front.get()) == expectedFront && actualRear[left] == expectedRear[left] &&
                actualRear[right] < expectedRear[right] &&
                actualRear[centreAlpha - 4] > actualRear[centreAlpha],
            "a burst boundary must clip only the obstructed part of its rear sprite");
    products.sprites.back().position.x = 1000;
    const auto culled = bench.gpu->render(plan, products, {}, &fog, settings, options);
    require(culled.ok && read(front.get())[centreAlpha] == 0, "stale foreground after culling");
}
/// One fixed step of the medium, from the same state, with walls, pushes of every kind and smoke sources:
/// the GPU's density and flow against Medium::step's. A grid of twice the cells keeps the amount of smoke.
void medium(Bench& bench) {
    const PlaneRect area{0, 0, 16, 9};
    const Wall wall(area, true);
    Medium cpu({.wind = {.4, .1}, .swirl = .5, .swirlSizeM = 2.5, .decay = .1, .seed = 11});
    cpu.place(area, {160, 90}, {80, 45}, false);
    const double dt = 1. / 60;
    std::vector<MediumPush> pushes{
        {.kind = MediumKind::Source, .centre = {5, 4.5}, .radius = 1.5, .amount = 4},
        {.kind = MediumKind::Vortex, .centre = {4, 4}, .radius = 2, .amount = 1.5},
        {.kind = MediumKind::Wind, .centre = {6, 5}, .radius = 3, .amount = 1, .directionRad = .3}};
    auto boundary = std::make_shared<BlastBoundary>();
    boundary->origin = {5, 4.5};
    boundary->distances.fill(1.3f);
    std::vector<DensitySplat> sources{{.centre = {6, 3}, .radius = .3, .perSecond = 6}};
    double time = 0;
    for (int k = 0; k < 40; ++k) {
        std::vector<MediumPush> now = pushes;
        if (k == 0) {
            now.push_back({.kind = MediumKind::Impulse, .centre = {5, 4}, .radius = 2, .amount = 2});
        }
        time += dt;
        cpu.step(dt, time, now, sources, wall.mask);
    }
    const Medium before = cpu;
    std::vector<MediumPush> last = pushes;
    last.push_back({.kind = MediumKind::Shockwave,
                    .centre = {5, 4.5},
                    .radius = 4,
                    .amount = 3,
                    .ringRadius = 1.2,
                    .width = .5,
                    .speed = 20,
                    .boundary = boundary});
    sources.push_back({.centre = {5, 5.7}, .radius = .65, .perSecond = 75, .boundary = boundary});
    last.push_back({.kind = MediumKind::Hollow, .centre = {5.5, 5}, .radius = .6, .amount = .4});
    last.push_back({.kind = MediumKind::Puff, .centre = {3, 6}, .radius = .8, .amount = 2});
    time += dt;
    cpu.step(dt, time, last, sources, wall.mask);

    const render::AetherMediumInputs in{
        .dt = dt, .time = time, .pushes = last, .sources = sources, .walls = &wall.mask};
    const render::AetherMediumStep gpu = bench.gpu->stepMedium(before, in, {.timePasses = true});
    require(gpu.ok, "the medium step failed: " + gpu.error);
    const auto floatDiff = [](float a, float b) { return double(std::abs(a - b)); };
    const auto vecDiff = [](math::Vec2 a, math::Vec2 b) { return math::length(a - b); };
    const double density = relativeL1(gpu.density, cpu.density(), floatDiff);
    const double flow = relativeL1(gpu.flow, cpu.velocity(), vecDiff);
    std::cout << "medium: density " << percent(density) << ", flow " << percent(flow) << "; " << gpu.ms
              << " ms, velocity " << gpu.passes[1].ms << " ms, density " << gpu.passes[2].ms << " ms\n";
    require(density < .02, "the medium's density differs by " + percent(density));
    require(flow < .01, "the medium's flow differs by " + percent(flow));

    render::AetherMediumInputs twice = in;
    twice.scale = 2;
    const render::AetherMediumStep fine = bench.gpu->stepMedium(before, twice);
    require(fine.ok && fine.densitySize == GridSize{320, 180}, "the step on twice the cells failed");
    const auto mean = [](const Grid<float>& g) {
        double sum = 0;
        for (const float v : g.cells) {
            sum += v;
        }
        return sum / double(std::max<std::size_t>(g.cells.size(), 1));
    };
    const double share = mean(fine.density) / mean(cpu.density());
    std::cout << "medium on twice the cells: mean density " << percent(share) << " of the CPU's, " << fine.ms
              << " ms\n";
    require(std::abs(share - 1) < .05, "twice the cells hold " + percent(share) + " of the smoke");
}
} // namespace

int main(int argc, char** argv) {
    if (argc < 3) {
        std::cerr << "usage: aether_gpu_tests <staged assets> <Aether fixtures>\n";
        return 1;
    }
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        std::cerr << "skipped: " << SDL_GetError() << '\n';
        return 77;
    }
    std::string why;
    SDL_GPUDevice* device = render::createAetherDevice(true, &why);
    if (!device) {
        std::cerr << "skipped, " << why << '\n';
        SDL_Quit();
        return 77;
    }
    int result = 0;
    {
        render::AetherGpu gpu(device, fs::path(argv[1]) / "shaders" / "aether");
        std::cout << "device: " << gpu.deviceName() << '\n';
        Bench bench{device, &gpu};
        try {
            require(gpu.ready(), "Aether's pipelines: " + gpu.error());
            transfer(bench);
            lightRange(bench);
            playback(bench);
            pixelShadows(bench);
            housing(bench);
            frame(bench, argv[2]);
            softRibbon(bench);
            without(bench);
            splitOverlay(bench);
            medium(bench);
        } catch (const std::exception& error) {
            std::cerr << error.what() << '\n';
            result = 1;
        }
    }
    SDL_DestroyGPUDevice(device);
    SDL_Quit();
    return result;
}
