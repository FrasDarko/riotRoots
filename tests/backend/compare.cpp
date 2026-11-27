#include "../../apps/foundry/lab.hpp"
#include "../../src/render/gpuResources.hpp"
#include "glPainter.hpp"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iostream>
#include <set>
#include <sys/resource.h>

namespace {
using namespace evaluation;
using namespace riot;
using namespace riot::paint;
using foundry::SdlOwner;
using World = std::shared_ptr<const organic::Structure>;
double elapsed(Uint64 start) {
    return double(SDL_GetTicksNS() - start) / 1e6;
}
double threadMs(const rusage& u) {
    return 1000. * (u.ru_utime.tv_sec + u.ru_stime.tv_sec) + .001 * (u.ru_utime.tv_usec + u.ru_stime.tv_usec);
}
rusage usage(int who) {
    rusage value{};
    if (getrusage(who, &value) != 0) {
        throw std::runtime_error("Cannot sample resource usage");
    }
    return value;
}
class SdlPass {
    SdlOwner<SDL_GPUDevice, SDL_DestroyGPUDevice> device;
    SdlOwner<SDL_Renderer, SDL_DestroyRenderer> renderer;
    SdlOwner<SDL_Texture, SDL_DestroyTexture> output;
    std::unique_ptr<PainterlyRenderer> painter;
    int width{}, height{};

public:
    explicit SdlPass(const std::filesystem::path& assets, DrawLayout layout) {
        auto properties = SDL_CreateProperties();
        requireGpu(properties != 0, "Create device settings");
        const bool configured =
            SDL_SetBooleanProperty(properties, SDL_PROP_GPU_DEVICE_CREATE_SHADERS_SPIRV_BOOLEAN, true) &&
            SDL_SetBooleanProperty(
                properties, SDL_PROP_GPU_DEVICE_CREATE_VULKAN_REQUIRE_HARDWARE_ACCELERATION_BOOLEAN, true);
        if (configured) {
            device.reset(SDL_CreateGPUDeviceWithProperties(properties));
        }
        SDL_DestroyProperties(properties);
        requireGpu(bool(device), "Create hardware SDL comparison device");
        const auto props = SDL_GetGPUDeviceProperties(device.get());
        SDL_Log("SDL %s | %s | %s", SDL_GetGPUDeviceDriver(device.get()),
                SDL_GetStringProperty(props, SDL_PROP_GPU_DEVICE_NAME_STRING, "unknown"),
                SDL_GetStringProperty(props, SDL_PROP_GPU_DEVICE_DRIVER_INFO_STRING, "unknown"));
        // SDL 3.4's windowless GPU compositor commits the active texture target on RenderPresent.
        // This gives both APIs a real submission and a completed offscreen frame without a swapchain.
        renderer.reset(SDL_CreateGPURenderer(device.get(), nullptr));
        requireGpu(bool(renderer), "Create offscreen GPU compositor");
        painter = std::make_unique<PainterlyRenderer>(device.get(), renderer.get(), assets, false, layout);
    }
    Sample draw(std::span<const Instance> scene, const Camera& camera, const Viewport& view,
                const Appearance& look) {
        if (width != view.pixelWidth || height != view.pixelHeight) {
            width = view.pixelWidth;
            height = view.pixelHeight;
            requireGpu(SDL_SetRenderTarget(renderer.get(), nullptr), "Detach previous comparison target");
            output.reset(SDL_CreateTexture(renderer.get(), SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET,
                                           width, height));
            requireGpu(bool(output), "Allocate composition target");
            requireGpu(SDL_SetRenderTarget(renderer.get(), output.get()), "Select composition target");
        }
        requireGpu(SDL_SetRenderDrawColor(renderer.get(), 18, 27, 33, 255) && SDL_RenderClear(renderer.get()),
                   "Clear comparison target");
        Sample sample;
        sample.render = painter->draw(scene, camera, view, look, true);
        sample.chunkTests = sample.render.chunkTests;
        sample.chunkBytes = sample.render.indexBytes;
        sample.indexMs = sample.render.layoutMs;
        auto mark = SDL_GetTicksNS();
        requireGpu(SDL_RenderPresent(renderer.get()), "Submit offscreen composition");
        sample.compositionMs = elapsed(mark);
        mark = SDL_GetTicksNS();
        requireGpu(SDL_WaitForGPUIdle(device.get()), "Complete offscreen composition");
        sample.drainMs = elapsed(mark);
        return sample;
    }
    void capture(const std::filesystem::path& path) {
        SdlOwner<SDL_Surface, SDL_DestroySurface> image(SDL_RenderReadPixels(renderer.get(), nullptr));
        requireGpu(bool(image) && SDL_SavePNG(image.get(), path.string().c_str()), "Save SDL capture");
    }
};
struct Scenario {
    const char* name;
    char model;
    int count = 1, width = 640, height = 400;
    Work work = Work::Full;
};
const Scenario cases[] = {{"world1", 'A'},
                          {"world10", 'A', 10},
                          {"world100", 'A', 100},
                          {"world1000", 'A', 1000},
                          {"moving1", 'A'},
                          {"moving4", 'A', 4},
                          {"moving16", 'A', 16},
                          {"layers1", 'A'},
                          {"layers3", 'A', 3},
                          {"layers8", 'A', 8},
                          {"tower", 'D'},
                          {"batchTower", 'D', 1, 640, 400, Work::Batch},
                          {"tower1080", 'D', 1, 1920, 1080},
                          {"zoom", 'D'},
                          {"zoomLarge", 'D', 1, 1280, 800},
                          {"fullBridge", 'E'},
                          {"croppedBridge", 'E'},
                          {"chunkBridge", 'E', 1, 640, 400, Work::Chunks},
                          {"chunkFull", 'E', 1, 640, 400, Work::Chunks},
                          {"silhouette", 'D'},
                          {"clearOnly", 'D', 1, 640, 400, Work::ClearOnly},
                          {"maskOnly", 'D', 1, 640, 400, Work::MaskOnly},
                          {"uniformOnly", 'D', 1, 640, 400, Work::UniformOnly},
                          {"switchOnly", 'D', 1, 640, 400, Work::SwitchOnly},
                          {"bindOnly", 'D', 1, 640, 400, Work::BindOnly},
                          {"emptyDraw", 'D', 1, 640, 400, Work::EmptyDraw},
                          {"flat", 'D', 1, 640, 400, Work::Flat}};
struct Scene {
    std::vector<Instance> objects;
    Appearance look;
    Camera camera;
    Viewport view;
    organic::Bounds bounds;
    std::string_view name;
    Scene(const Scenario& spec, const World& world)
        : objects(spec.count, {world, false}), view{spec.width, spec.height, spec.width, spec.height},
          bounds(contourBounds(world->contours)), name(spec.name) {
        camera.center = {(bounds.left + bounds.right) * .5, (bounds.top + bounds.bottom) * .5};
        camera.zoom = std::min(view.pixelWidth * .88 / (bounds.right - bounds.left),
                               view.pixelHeight * .82 / (bounds.bottom - bounds.top)) /
                      camera.pixelsPerMeter(view);
        if (name.starts_with("world")) {
            for (size_t i = 0; i < objects.size(); ++i) {
                objects[i].offset = {double(i % 32) * 40, double(i / 32) * 40};
            }
        } else if (name.starts_with("moving")) {
            const auto side = int(std::sqrt(spec.count));
            camera.zoom /= side;
        } else if (name == "croppedBridge" || name == "chunkBridge") {
            camera.center = {18, -2};
            camera.zoom = 2.5;
        } else if (name == "silhouette") {
            look.view = View::Silhouette;
        }
    }
    void pose(int step) {
        // A sample index drives every transform. No wall clock or gameplay state enters the frame.
        const double phase = step * .06;
        if (name.starts_with("moving") || name.starts_with("layers")) {
            const auto side = int(std::sqrt(objects.size()));
            for (size_t i = 0; i < objects.size(); ++i) {
                auto& o = objects[i];
                o.rear = i % 2 == 1;
                if (name.starts_with("moving")) {
                    o.offset = {((i % side) - .5 * (side - 1)) * (bounds.right - bounds.left) * 1.06 +
                                    .13 * std::sin(phase + i),
                                ((i / side) - .5 * (side - 1)) * (bounds.bottom - bounds.top) * 1.04 +
                                    .12 * std::cos(phase * .9 + i)};
                } else {
                    o.offset = {.26 * double(i) + .12 * std::sin(phase + i),
                                -.12 * double(i) + .1 * std::cos(phase + i)};
                }
            }
        } else if (name == "croppedBridge" || name == "chunkBridge") {
            camera.center.x = 18 + .5 * std::sin(phase);
        }
    }
};
struct Record {
    std::ofstream frames;
    std::string backend;
    explicit Record(const std::filesystem::path& dir, const std::string& api)
        : frames(dir / "frames.csv"), backend(api) {
        frames.exceptions(std::ios::badbit | std::ios::failbit);
        frames << "backend,case,op,index,width,height,total,visible,draws,vertices,chunk_tests,chunk_bytes,"
                  "mesh_bytes,map_bytes,target_bytes,builds,uploads,mask_ms,uv_ms,decode_ms,upload_ms,encode_"
                  "ms,submit_ms,wait_ms,gpu_ms,compose_ms,drain_ms,frame_ms,thread_ms,voluntary,involuntary,"
                  "minor_faults,major_faults,rss_peak_kib,index_ms\n";
    }
    template <class Draw> void frame(const Scene& scene, std::string_view op, int index, Draw draw) {
        auto before = usage(RUSAGE_THREAD);
        auto start = SDL_GetTicksNS();
        const auto s = draw();
        auto total = elapsed(start);
        auto after = usage(RUSAGE_THREAD);
        const auto& r = s.render;
        if (op != "first" && (r.builds || r.mapUploads || r.decodeMs || r.uploadMs)) {
            throw std::runtime_error("Warm frame rebuilt or uploaded resources");
        }
        if (!r.visible || (scene.name.starts_with("world") && r.visible != 1) ||
            ((scene.name.starts_with("layers") || scene.name.starts_with("moving")) &&
             r.visible != scene.objects.size())) {
            throw std::runtime_error("Unexpected visible instance count");
        }
        frames << backend << ',' << scene.name << ',' << op << ',' << index << ',' << scene.view.pixelWidth
               << ',' << scene.view.pixelHeight << ',' << scene.objects.size() << ',' << r.visible << ','
               << r.draws << ',' << r.vertices << ',' << s.chunkTests << ',' << s.chunkBytes << ','
               << r.meshBytes << ',' << r.textureBytes << ',' << r.targetBytes << ',' << r.builds << ','
               << r.mapUploads << ',' << r.maskMs << ',' << r.uvMs << ',' << r.decodeMs << ',' << r.uploadMs
               << ',' << r.encodeMs << ',' << r.submitMs << ',' << r.fenceMs << ',' << s.gpuMs << ','
               << s.compositionMs << ',' << s.drainMs << ',' << total << ','
               << threadMs(after) - threadMs(before) << ',' << after.ru_nvcsw - before.ru_nvcsw << ','
               << after.ru_nivcsw - before.ru_nivcsw << ',' << after.ru_minflt - before.ru_minflt << ','
               << after.ru_majflt - before.ru_majflt << ',' << usage(RUSAGE_SELF).ru_maxrss << ','
               << s.indexMs << '\n';
    }
};
// Replay the four original N3B operations, including their cumulative pan and zoom.
template <class Draw> void zoomStep(Scene& scene, Record& record, int i, Draw draw) {
    scene.look = {};
    record.frame(scene, "static", i, draw);
    scene.camera.center.x += .025;
    record.frame(scene, "pan", i, draw);
    scene.camera.zoom *= 1.006;
    record.frame(scene, "zoom", i, draw);
    scene.look.light[0] = i % 2 ? .65f : -.65f;
    record.frame(scene, "light", i, draw);
}
void replayLegacy(const std::filesystem::path& folder, int samples, const std::filesystem::path& assets) {
    // Match the original D/640 diagnostic, including its window-backed flush without presentation.
    // The controlled offscreen run separately submits and drains the compositor every frame.
    SdlOwner<SDL_Window, SDL_DestroyWindow> window(
        SDL_CreateWindow("N3B pacing replay", 800, 500, SDL_WINDOW_HIDDEN));
    requireGpu(bool(window), "Create pacing replay window");
    foundry::Graphics graphics(window.get());
    requireGpu(graphics.gpuDevice() != nullptr, "Create pacing replay device");
    PainterlyRenderer painter(graphics.gpuDevice(), graphics.drawTarget(), assets, false, DrawLayout::Source);
    auto world = std::make_shared<const organic::Structure>(organic::generate(foundry::exampleInput(3, 37)));
    Scenario spec{"zoom", 'D'};
    Scene scene(spec, world);
    Record record(folder, "legacy");
    auto draw = [&]() {
        Sample s;
        s.render = painter.draw(scene.objects, scene.camera, scene.view, scene.look, true);
        auto start = SDL_GetTicksNS();
        requireGpu(SDL_FlushRenderer(graphics.drawTarget()), "Flush original composition");
        s.compositionMs = elapsed(start);
        return s;
    };
    record.frame(scene, "first", -1, draw);
    for (int i = 0; i < samples; ++i) {
        zoomStep(scene, record, i, draw);
    }
}
void describeGeometry(const World& world, const Catalog& catalog, const std::filesystem::path& file) {
    const auto mesh = prepareMesh(*world, catalog);
    std::ofstream rows(file);
    rows << "material,draws,vertices\nmask,1," << mesh.maskCount << '\n';
    for (size_t slot = 0; slot < catalog.size(); ++slot) {
        size_t draws = 0, vertices = 0;
        for (const auto& batch : mesh.batches) {
            if (size_t(batch.material) == slot) {
                ++draws;
                vertices += batch.count;
            }
        }
        if (draws) {
            rows << catalog[slot].id << ',' << draws << ',' << vertices << '\n';
        }
    }
}
void run(const std::string& api, const std::filesystem::path& folder, int samples, bool captures) {
    std::filesystem::create_directories(folder);
    const auto start = SDL_GetTicksNS();
    requireGpu(SDL_Init(SDL_INIT_VIDEO), "Initialize comparison video");
    SdlOwner<SDL_Window, SDL_DestroyWindow> window;
    std::unique_ptr<GlPainter> gl;
    std::unique_ptr<SdlPass> sdl;
    const auto assets = std::filesystem::path(SDL_GetBasePath()) / "assets";
    if (api == "legacy") {
        replayLegacy(folder, samples, assets);
        return;
    }
    if (api == "gl") {
        requireGpu(SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3) &&
                       SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3) &&
                       SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE),
                   "Request 3.3 core");
        window.reset(SDL_CreateWindow("N3C comparison", 320, 200, SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN));
        requireGpu(bool(window), "Open comparison context window");
        gl = std::make_unique<GlPainter>(window.get(), assets);
    } else if (api == "sdl" || api == "production") {
        sdl = std::make_unique<SdlPass>(assets, api == "sdl" ? DrawLayout::Source : DrawLayout::Optimized);
    } else {
        throw std::invalid_argument("Expected gl, sdl, production or legacy");
    }
    std::ofstream(folder / "startup.txt")
        << elapsed(start) << " ms including SDL video, device, programs and catalog\n";
    Record record(folder, api);
    std::map<char, World> worlds;
    std::set<char> sceneGeometry;
    for (const auto& spec : cases) {
        if (!gl && spec.work != Work::Full) {
            continue;
        }
        auto& world = worlds[spec.model];
        if (!world) {
            world = std::make_shared<const organic::Structure>(
                organic::generate(foundry::exampleInput(spec.model - 'A', 37)));
        }
        if (captures && sceneGeometry.insert(spec.model).second) {
            describeGeometry(world, loadCatalog(assets / "materials/catalog.json"),
                             folder / (std::string("geometry-") + spec.model + ".csv"));
        }
        Scene scene(spec, world);
        auto draw = [&]() {
            return gl ? gl->draw(scene.objects, scene.camera, scene.view, scene.look, spec.work)
                      : sdl->draw(scene.objects, scene.camera, scene.view, scene.look);
        };
        scene.pose(0);
        record.frame(scene, "first", -1, draw);
        auto capture = [&](std::string label) {
            const auto path = folder / (label + ".png");
            if (gl) {
                gl->capture(path);
            } else {
                sdl->capture(path);
            }
        };
        if (captures &&
            (scene.name == "tower" || scene.name == "batchTower" || scene.name == "layers3" ||
             scene.name == "croppedBridge" || scene.name == "chunkBridge" || scene.name == "fullBridge" ||
             scene.name == "chunkFull" || scene.name == "silhouette")) {
            capture(spec.name);
            if (scene.name == "layers3") {
                auto original = scene.objects;
                // Group planes while preserving each plane's order, then remove the rear contributor.
                std::stable_partition(scene.objects.begin(), scene.objects.end(),
                                      [](const Instance& o) { return o.rear; });
                draw();
                capture("layersGrouped");
                std::erase_if(scene.objects, [](const Instance& o) { return o.rear; });
                draw();
                capture("layersFrontOnly");
                scene.objects = std::move(original);
            }
            if (gl && scene.name == "tower") {
                auto counts = gl->countSamples(scene.objects, scene.camera, scene.view, scene.look);
                std::ofstream(folder / "tower-samples.txt") << counts[0] << " mask fan samples, " << counts[1]
                                                            << " material samples passing stencil\n";
            }
            if (scene.name == "tower" || scene.name == "batchTower") {
                auto home = scene.camera;
                const auto& trunk = *std::find_if(world->parts.begin(), world->parts.end(),
                                                  [](const auto& part) { return part.kind == "trunk"; });
                scene.camera.center = trunk.guide.front();
                scene.camera.center.y -= .35;
                scene.camera.zoom = 6;
                draw();
                capture(std::string(spec.name) + "Foot");
                scene.look.light[0] *= -1;
                draw();
                capture(std::string(spec.name) + "Right");
                scene.look = {};
                scene.camera = home;
            }
            if (scene.name == "croppedBridge" || scene.name == "chunkBridge") {
                for (int step : {25, 75, 99}) {
                    scene.pose(step);
                    draw();
                    capture(std::string(spec.name) + std::to_string(step));
                }
                scene.pose(0);
            }
            if (scene.name == "croppedBridge") {
                for (int mode = int(View::Coverage); mode < int(View::Count); ++mode) {
                    scene.look.view = static_cast<View>(mode);
                    draw();
                    capture("channel" + std::to_string(mode));
                }
                scene.look = {};
            }
        }
        for (int i = 0; i < samples; ++i) {
            scene.pose(i);
            if (scene.name.starts_with("zoom")) {
                zoomStep(scene, record, i, draw);
            } else {
                record.frame(scene, "warm", i, draw);
            }
        }
        record.frames.flush();
    }
}
} // namespace
int main(int argc, char** argv) {
    if (argc != 4 && argc != 5) {
        return 2;
    }
    try {
        const int samples = std::stoi(argv[3]);
        if (samples < 1 || samples > 1000) {
            throw std::invalid_argument("Sample count outside 1..1000");
        }
        run(argv[1], argv[2], samples, argc == 5 && std::string_view(argv[4]) == "capture");
        SDL_Quit();
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        SDL_Quit();
        return 1;
    }
}
