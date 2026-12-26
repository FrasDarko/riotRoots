#include "panels/workbench.hpp"
#include "prkos/buildInfo/buildInfo.hpp"
#include "prkos/platform/graphicsDevice.hpp"
#include "prkos/platform/window.hpp"
#include "prkos/sokrat/samples.hpp"
#include "toolkit/uiContext.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <set>
#include <string_view>

namespace {
struct Options {
    std::filesystem::path source, output, capture, recipe, library, exportLibrary;
    bool construction = false, stress = false, bloom = false, field = false, flat = false, grid = false;
    double zoom = 0, centre = 50, room = 4, moisture = .75;
    nursery::veg::Grass grass{};
    nursery::veg::FlowerDetail lod{};
    bool benchmark = false, vulkan = false, axes = false, limits = false, focus = false;
    int tab = 0, detail = 0;
    bool patch = false;
    std::filesystem::path profile;
    bool assembly = false, graph = false, clean = false, surfacePanel = false, flatAssembly = false;
    std::filesystem::path document;
    std::string organ = "petal.1";
};
Options parse(nursery::Studio& studio, int argc, char** argv) {
    Options o;
    o.source = prkos::platform::assetRoot() / "vegetation/flower.plant.json";
    for (int i = 1; i < argc; ++i) {
        std::string option = argv[i];
        auto value = [&]() {
            if (++i >= argc) {
                throw std::runtime_error("Missing value for " + option);
            }
            return std::string(argv[i]);
        };
        auto number = [&](double low, double high) {
            auto text = value();
            size_t parsed = 0;
            double x = std::stod(text, &parsed);
            if (parsed != text.size() || !std::isfinite(x) || x < low || x > high) {
                throw std::runtime_error("Invalid " + option);
            }
            return x;
        };
        if (option == "--grass-patch") {
            o.patch = true;
        } else if (option == "--profile") {
            o.profile = value();
            o.patch = true;
        } else if (option == "--capture") {
            o.capture = value();
        } else if (option == "--open") {
            o.source = value();
        } else if (option == "--export") {
            o.output = value();
        } else if (option == "--assembly" || option == "--graph" || option == "--clean") {
            o.assembly = true;
            if (option == "--graph") {
                o.graph = true;
            }
            if (option == "--clean") {
                o.clean = true;
            }
        } else if (option == "--modifiers" || option == "--assembly-2d") {
            o.assembly = true;
            if (option == "--modifiers") {
                o.surfacePanel = true;
            } else {
                o.flatAssembly = true;
            }
        } else if (option == "--document") {
            o.assembly = true;
            o.document = value();
        } else if (option == "--organ") {
            o.assembly = true;
            o.organ = value();
        } else if (option == "--construction") {
            o.construction = true;
        } else if (option == "--recipe") {
            o.recipe = value();
            o.construction = true;
        } else if (option == "--surface-lod") {
            auto mode = value();
            if (mode == "full") {
                o.detail = 1;
            } else if (mode == "reduced") {
                o.detail = 2;
            } else if (mode == "projected") {
                o.detail = 3;
            } else if (mode == "compare") {
                o.detail = 4;
            } else {
                throw std::runtime_error("Expected full, reduced, projected or compare");
            }
            o.construction = true;
        } else if (option == "--field") {
            o.field = true;
        } else if (option == "--stress") {
            o.field = o.stress = true;
            o.centre = 1500;
        } else if (option == "--flowers") {
            auto mode = value();
            if (mode == "full") {
                o.lod = nursery::veg::FlowerDetail::Full;
            } else if (mode == "reduced") {
                o.lod = nursery::veg::FlowerDetail::Reduced;
            } else if (mode == "coverage") {
                o.lod = nursery::veg::FlowerDetail::Coverage;
            } else {
                throw std::runtime_error("Expected full, reduced or coverage");
            }
        } else if (option == "--flat") {
            o.field = o.flat = true;
        } else if (option == "--cells") {
            o.grid = true;
        } else if (option == "--zoom") {
            o.zoom = number(.002, 128);
        } else if (option == "--headroom") {
            o.field = true;
            o.room = number(0, 4);
        } else if (option == "--moisture") {
            o.field = true;
            o.moisture = number(0, 1);
        } else if (option == "--camera") {
            o.centre = number(0, 3000);
        } else if (option == "--library") {
            o.library = value();
            o.field = true;
        } else if (option == "--export-library") {
            o.exportLibrary = value();
        } else if (option == "--grass") {
            o.field = true;
            auto mode = value();
            if (mode == "blades") {
                o.grass = nursery::veg::Grass::Blades;
            } else if (mode == "tufts") {
                o.grass = nursery::veg::Grass::Tufts;
            } else if (mode == "strip") {
                o.grass = nursery::veg::Grass::Strip;
            } else {
                throw std::runtime_error("Expected blades, tufts or strip");
            }
        } else if (option == "--benchmark") {
            o.benchmark = true;
        } else if (option == "--vulkan") {
            o.vulkan = true;
        } else if (option == "--axes") {
            o.axes = true;
        } else if (option == "--limits") {
            o.limits = true;
        } else if (option == "--bloom") {
            o.focus = o.bloom = true;
        } else if (option == "--focus") {
            o.focus = true;
        } else if (option == "--panel") {
            auto letter = value();
            if (letter.size() != 1 || letter[0] < 'A' || letter[0] > 'D') {
                throw std::runtime_error("Expected panel A to D");
            }
            studio.selected = letter[0] - 'A';
        } else if (option == "--inspect") {
            o.tab = 2;
        } else if (option == "--habitat") {
            o.tab = 1;
        } else if (option == "--growth") {
            studio.frame.growth = number(0, 1);
            studio.paused = true;
        } else if (option == "--time") {
            studio.frame.seconds = number(0, 3600);
        } else if (option == "--wind") {
            studio.frame.wind = number(-1, 1);
        } else if (option == "--touch") {
            studio.frame.contact = number(-60, 60) * nursery::veg::degree;
        } else if (option == "--depth") {
            studio.depth = number(-.4, .4);
        } else if (option == "--forms") {
            studio.mode = nursery::Mode::Forms;
        } else if (option == "--variants") {
            studio.mode = nursery::Mode::Seeds;
        } else {
            throw std::runtime_error("Unknown option " + option);
        }
    }
    if (o.assembly && (o.field || o.construction)) {
        throw std::runtime_error("Run Assembly separately from Field and Library views");
    }
    if (!o.exportLibrary.empty() && (!o.library.empty() || !o.output.empty())) {
        throw std::runtime_error("Run --export-library separately from --library and --export");
    }
    if (o.benchmark && (!o.capture.empty() || !o.output.empty() || !o.exportLibrary.empty())) {
        throw std::runtime_error("Run --benchmark separately from capture and export");
    }
    return o;
}
int run(nursery::Studio& studio, const Options& options) {
    using namespace prkos::platform;
    VideoSession video;
    Window window({.title = "Nursery 0.4",
                   .width = options.benchmark ? 1920 : 1440,
                   .height = options.benchmark ? 1080 : 900,
                   .minimumWidth = 1024,
                   .minimumHeight = 650,
                   .hidden = options.benchmark || !options.capture.empty()});
    GraphicsDevice graphics(window.handle(), options.vulkan);
    auto* renderer = graphics.renderer();
    toolkit::UiContext ui(window.handle(), renderer);
    nursery::Garden garden(graphics.gpu(), renderer, assetRoot());
    if (options.assembly) {
        auto& a = garden.assembly;
        if (options.document.empty()) {
            a.start(studio.species);
        } else {
            a.open(options.document);
        }
        a.selection = options.organ;
        a.surfacePanel = options.surfacePanel;
        a.surfaces = !options.flatAssembly;
        a.guides = !options.clean;
        a.graph = options.graph;
        a.bloom = options.bloom;
        if (options.zoom > 0) {
            a.camera.zoom = float(options.zoom);
        }
    }
    garden.parts.enabled = options.construction;
    garden.parts.wait = !options.capture.empty() || options.benchmark;
    garden.parts.detail = options.detail;
    if (!options.recipe.empty()) {
        garden.parts.open(options.recipe);
    }
    if (options.construction && options.zoom > 0) {
        garden.parts.camera.zoom = float(std::clamp(options.zoom, .02, 12.));
    }
    garden.meadow.enabled = options.field && !options.construction;
    garden.meadow.flat = options.flat && !options.stress;
    garden.meadow.longField = options.stress;
    garden.meadow.view.flowerDetail = options.lod;
    garden.meadow.grid = options.grid;
    garden.meadow.camera.zoom = options.zoom > 0 ? float(options.zoom)
                                : options.stress ? 8.f / 3000
                                : options.flat   ? .08f
                                                 : 1.f;
    garden.meadow.room = options.room;
    garden.meadow.moisture = options.moisture;
    garden.meadow.view.centre.x = options.centre;
    garden.meadow.view.grass = options.grass;
    if (!options.library.empty()) {
        garden.meadow.open(options.library);
    }
    if (options.field) {
        garden.meadow.prepare(studio);
    }
    garden.axes = options.axes;
    garden.sectors = options.limits;
    garden.focus = options.focus;
    garden.bloom = options.bloom;
    if (!options.field && options.zoom > 0) {
        garden.camera.zoom = float(std::max(.1, options.zoom));
    }
    nursery::Workbench bench;
    bench.grass.setup(graphics.gpu(), renderer, assetRoot());
    bench.grass.active = options.patch;
    if (!options.profile.empty()) {
        bench.grass.open(options.profile);
    }
    bench.backend = graphics.backendName();
    bench.source = options.source;
    bench.examples = assetRoot() / "vegetation";
    bench.tab = options.tab;
    prkos::sokrat::Samples samples(600);
    size_t peakMaps = 0, priorMaps = 0, changes = 0;
    if (options.benchmark) {
        SDL_SetRenderVSync(renderer, 0);
        std::set<std::uint32_t> meshes;
        size_t bytes = 0;
        for (const auto& p : studio.plants) {
            if (auto* f = p.selection.best()) {
                meshes.insert(f->meshId);
            }
            bytes += p.mesh.size() * sizeof(nursery::veg::Vertex);
        }
        std::cout << "Distinct meshes " << meshes.size() << ", static mesh bytes " << bytes
                  << ", vertex bytes " << sizeof(nursery::veg::Vertex) << "\n";
    }
    Uint64 previous = SDL_GetTicksNS();
    for (std::uint64_t n = 0;; ++n) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_EVENT_QUIT || e.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) {
                return 0;
            }
            ui.process(e);
        }
        auto view = window.viewport();
        auto now = SDL_GetTicksNS();
        if (options.capture.empty()) {
            studio.advance(options.benchmark ? 1. / 60. : (now - previous) * 1e-9);
        }
        const auto startFrame = previous;
        previous = now;
        if (!drawable(view) || window.minimized()) {
            SDL_Delay(50);
            continue;
        }
        ui.begin(float(view.pixelHeight) / view.windowHeight, SDL_GetWindowDisplayScale(window.handle()));
        SDL_SetRenderDrawColor(renderer, 17, 26, 27, 255);
        SDL_RenderClear(renderer);
        bench.draw(studio, garden, ui.title());
        ui.finish();
        if (options.capture.empty()) {
            const double work = (SDL_GetTicksNS() - now) * 1e-6;
            garden.record(work, (now - startFrame) * 1e-9);
        }
        if (!options.capture.empty() && n >= 2) {
            SdlOwner<SDL_Surface, SDL_DestroySurface> surface(SDL_RenderReadPixels(renderer, nullptr));
            checkSdl(surface && SDL_SavePNG(surface.get(), options.capture.string().c_str()),
                     "Save Nursery capture");
            std::cout << graphics.backendName() << " - " << options.capture << '\n';
            return 0;
        }
        checkSdl(SDL_RenderPresent(renderer), "Present Nursery");
        // A hidden window does not throttle submissions against a visible swapchain.
        // Finish each measured frame so the benchmark cannot queue hundreds of targets.
        if (options.benchmark && graphics.gpu()) {
            checkSdl(SDL_WaitForGPUIdle(graphics.gpu()), "Finish Nursery benchmark frame");
        }
        const double elapsed = (SDL_GetTicksNS() - now) * 1e-6;
        if (options.benchmark) {
            const auto resident = garden.parts.mapBytes();
            peakMaps = std::max(peakMaps, resident);
            if (n >= 120) {
                samples.add(elapsed);
                changes += resident != priorMaps;
            }
            priorMaps = resident;
            if (samples.count() == 600) {
                if (options.assembly || options.construction) {
                    std::cout << "Surface maps including mips, peak bytes " << peakMaps << ", final sets "
                              << garden.parts.mapCount() << ", byte count changes after warm-up " << changes
                              << '\n';
                }
                std::cout << graphics.backendName() << " " << view.pixelWidth << "x" << view.pixelHeight
                          << " 600 completed editor frames including present (ms), median "
                          << samples.percentile(.5) << ", p95 " << samples.percentile(.95) << ", p99 "
                          << samples.percentile(.99) << ", max " << samples.largest() << "\n";
                return 0;
            }
        } else if (elapsed < 16) {
            SDL_Delay(Uint32(16 - elapsed));
        }
    }
}
} // namespace
int main(int argc, char** argv) {
    if (argc == 2 && std::string_view(argv[1]) == "--version") {
        return prkos::printBuildInfo("nursery");
    }
    try {
        nursery::Studio studio;
        const auto options = parse(studio, argc, argv);
        const auto start = SDL_GetTicksNS();
        studio.open(options.source);
        if (options.benchmark) {
            std::cout << "Load and resolve four panels (ms) " << (SDL_GetTicksNS() - start) * 1e-6 << "\n";
        }
        if (!options.exportLibrary.empty()) {
            nursery::Meadow meadow;
            meadow.examples = prkos::platform::assetRoot() / "vegetation";
            meadow.prepare(studio);
            nursery::veg::exportLibrary(meadow.library, options.exportLibrary);
            if (options.capture.empty()) {
                return 0;
            }
        }
        if (!options.output.empty()) {
            if (options.patch) {
                prkos::grass::save(
                    prkos::grass::load(options.profile.empty()
                                           ? prkos::platform::assetRoot() / "vegetation/meadow.grass.json"
                                           : options.profile),
                    options.output);
            } else {
                studio.exportSelected(options.output);
            }
            if (options.capture.empty()) {
                return 0;
            }
        }
        return run(studio, options);
    } catch (const std::exception& e) {
        std::cerr << "Nursery: " << e.what() << '\n';
        return 1;
    }
}
