#include "editing/editSession.hpp"
#include "riot/runtime/levelScene.hpp"
#include "labs/lab.hpp"
#include "render/src/geologyMesh.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <sys/resource.h>
namespace {
using namespace riot;
using namespace riot::paint;
double since(Uint64 start) {
    return double(SDL_GetTicksNS() - start) / 1e6;
}
LevelDocument yard() {
    LevelDocument doc;
    doc.authored = foundry::exampleInput(4, 37);
    // Different spans, slopes, names and bearings create independent geometry identities and seeds.
    for (int i = 1; i <= 15; ++i) {
        double x = 60. * i;
        auto id = doc.allocateId("deck");
        doc.authored.paths.push_back({id, {{x, 0}, {x + 3, -.15 * i}, {x + 8 + .2 * i, -.1 * i}}});
        doc.authored.anchors.push_back({doc.allocateId("mount"), {x + 3.5, 4.5 + .13 * i}});
    }
    return doc;
}
void run(const std::filesystem::path& file, int frames, const char* level, const char* reloadFixture) {
    foundry::SdlOwner<SDL_Window, SDL_DestroyWindow> window(
        SDL_CreateWindow("Foundry renderer pacing", 1920, 1080, 0));
    foundry::checkSdl(bool(window), "Open pacing window");
    foundry::Graphics graphics(window.get());
    auto* device = graphics.gpuDevice();
    foundry::checkSdl(device != nullptr, "Select hardware GPU");
    auto* renderer = graphics.drawTarget();
    int w{}, h{};
    foundry::checkSdl(SDL_GetRenderOutputSize(renderer, &w, &h), "Measure drawable");
    Viewport view{w, h, w, h};
    PainterlyRenderer painter(device, renderer, std::filesystem::path(SDL_GetBasePath()) / "assets");
    foundry::EditSession session;
    session.replace(level ? LevelDocument::load(level) : yard());
    const auto& doc = session.document();
    const auto industrial = std::ranges::find_if(doc.authored.paths, [&](const auto& p) {
        return doc.generatorFor(p.id) == SurfaceGenerator::Industrial;
    });
    const bool editRoom = !doc.regions.empty() && doc.regions.front().envelope.has_value();
    if (!editRoom && doc.authored.paths.empty()) {
        throw std::runtime_error("Pacing edits require a walk or room");
    }
    const auto initial = editRoom                                 ? organic::Path{}
                         : industrial == doc.authored.paths.end() ? doc.authored.paths.back()
                                                                  : *industrial;
    std::vector<Instance> objects;
    auto refresh = [&]() {
        prepareLevelScene(objects, session.document(), session.islands());
        if (!level && objects.size() != 16) {
            throw std::runtime_error("Expected 16 unique connected assemblies");
        }
    };
    refresh();
    const auto catalog =
        loadCatalog(std::filesystem::path(SDL_GetBasePath()) / "assets/materials/catalog.json");
    auto countVertices = [&]() {
        size_t total = 0;
        for (const auto& object : objects) {
            if (object.world) {
                total += prepareMesh(*object.world, catalog).vertices.size();
            } else if (object.facade) {
                total += prepareFacade(*object.facade, catalog, object.rearEnvelope).vertices.size();
            } else if (object.geology) {
                total += prepareGeology(*object.geology, catalog).vertices.size();
            }
        }
        return total;
    };
    const auto initialVertices = countVertices();
    std::ofstream csv(file);
    csv.exceptions(std::ios::badbit | std::ios::failbit);
    csv << "frame,width,height,total,initial_vertices,visible,draws,vertices,builds,reused,uploads,mesh_"
           "bytes,index_bytes,map_bytes,target_bytes,chunk_tests,edit_ms,generated,encode_ms,submit_ms,wait_"
           "ms,draw_ms,present_ms,frame_ms,peak_rss_kib,minor_faults,voluntary,involuntary\n";
    Camera camera;
    for (int i = 0; i < frames; ++i) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_EVENT_QUIT) {
                throw std::runtime_error("Window closed during pacing");
            }
        }
        const auto start = SDL_GetTicksNS();
        double editMs = 0;
        size_t generated = 0;
        // Sweep the whole yard, then crop and traverse the long connected bridge. A periodic
        // overview pins all resident assemblies, including newly authored local replacements.
        double phase = i * .035;
        camera.center = {18 + 15 * std::sin(phase), -1};
        camera.zoom = 1.2 + .6 * std::sin(phase * .6);
        if (level) {
            camera.center = {3 * std::sin(phase), 0};
            camera.zoom = (editRoom ? .76 : .45) + .09 * std::sin(phase * .6);
        } else if (i % 360 < 90) {
            camera.center = {420, 1};
            camera.zoom = .016;
        } else if (i % 360 < 180) {
            camera.center.x = 20 + (i % 360 - 90) * 9.2;
            camera.zoom = .22;
        }
        if (i % 90 == 45) {
            if (editRoom) {
                auto region = session.document().regions.front();
                region.envelope->depthM = (i / 90) % 2 == 0 ? 3.2 : 2.4;
                session.updateRegion(std::move(region));
            } else {
                auto points = initial.points;
                points.front().y += (i / 90) % 2 == 0 ? .25 : -.2;
                session.reshape(initial.id, std::move(points));
            }
            refresh();
            editMs = since(start);
            generated = editRoom ? session.stats().architecture.generated : session.stats().generated;
            if (generated != 1) {
                throw std::runtime_error("Edit invalidated independent structures");
            }
        }
        SDL_SetRenderDrawColor(renderer, 18, 27, 33, 255);
        SDL_RenderClear(renderer);
        Appearance look;
        look.light[0] = float(.72 * std::sin(phase));
        auto drawStart = SDL_GetTicksNS();
        auto stats = painter.draw(objects, camera, view, look, i % 60 == 30);
        auto drawMs = since(drawStart);
        auto present = SDL_GetTicksNS();
        foundry::checkSdl(SDL_RenderPresent(renderer), "Present pacing frame");
        auto presentMs = since(present);
        const auto frame = since(start);
        rusage usage{};
        getrusage(RUSAGE_SELF, &usage);
        csv << i << ',' << w << ',' << h << ',' << objects.size() << ',' << initialVertices << ','
            << stats.visible << ',' << stats.draws << ',' << stats.vertices << ',' << stats.builds << ','
            << stats.reused << ',' << stats.mapUploads << ',' << stats.meshBytes << ',' << stats.indexBytes
            << ',' << stats.textureBytes << ',' << stats.targetBytes << ',' << stats.chunkTests << ','
            << editMs << ',' << generated << ',' << stats.encodeMs << ',' << stats.submitMs << ','
            << stats.fenceMs << ',' << drawMs << ',' << presentMs << ',' << frame << ',' << usage.ru_maxrss
            << ',' << usage.ru_minflt << ',' << usage.ru_nvcsw << ',' << usage.ru_nivcsw << '\n';
    }
    if (level) {
        // Read back two verification frames after timing. Both use the final edit,
        // camera and lights. Row padding is outside the visible image.
        PainterlyRenderer reference(device, renderer, std::filesystem::path(SDL_GetBasePath()) / "assets",
                                    false, DrawLayout::Source);
        auto read = [&](PainterlyRenderer& pass) {
            SDL_SetRenderDrawColor(renderer, 18, 27, 33, 255);
            foundry::checkSdl(SDL_RenderClear(renderer), "Clear comparison frame");
            pass.draw(objects, camera, view, {}, true);
            foundry::SdlOwner<SDL_Surface, SDL_DestroySurface> image(SDL_RenderReadPixels(renderer, nullptr));
            foundry::checkSdl(bool(image), "Read comparison frame");
            return image;
        };
        auto optimized = read(painter), source = read(reference);
        const auto samePixels = [&](SDL_Surface* a, SDL_Surface* b) {
            const size_t rowBytes = size_t(w) * SDL_BYTESPERPIXEL(a->format);
            if (a->format != b->format) {
                return false;
            }
            for (int row = 0; row < h; ++row) {
                if (std::memcmp(static_cast<const char*>(a->pixels) + row * a->pitch,
                                static_cast<const char*>(b->pixels) + row * b->pitch, rowBytes)) {
                    return false;
                }
            }
            return true;
        };
        if (!samePixels(source.get(), optimized.get())) {
            throw std::runtime_error("Mixed source-order pixel comparison failed");
        }
        SDL_Log("Source-order comparison passed at %d x %d", w, h);
        if (reloadFixture) {
            const std::filesystem::path scratch = reloadFixture;
            const auto registration = scratch / "materials/skins/reload-fixture.json";
            if (!std::filesystem::is_regular_file(registration)) {
                throw std::runtime_error("Missing private reload fixture");
            }
            session.assignSkin(SkinScope::Document, {}, "reload-fixture");
            refresh();
            PainterlyRenderer editable(device, renderer, scratch);
            auto first = read(editable);
            if (!editable.skins().diagnostics.empty()) {
                throw std::runtime_error(editable.skins().diagnostics.front());
            }
            const auto pigment = scratch / "materials/test-pigment.png";
            std::filesystem::copy_file(scratch / "alternate.png", pigment,
                                       std::filesystem::copy_options::overwrite_existing);
            editable.reloadSkins();
            auto second = read(editable);
            if (samePixels(first.get(), second.get()) || !editable.skins().diagnostics.empty()) {
                throw std::runtime_error("Replacing the registered albedo did not change the native frame");
            }
            const auto stats = editable.draw(objects, camera, view, {}, true);
            if (stats.builds || stats.mapUploads) {
                throw std::runtime_error("Reload regenerated or reuploaded warm geometry");
            }
            std::ofstream(pigment, std::ios::trunc) << "invalid test PNG";
            editable.reloadSkins();
            if (editable.skins().diagnostics.empty()) {
                throw std::runtime_error("Corrupt PNG produced no diagnostic");
            }
            auto fallback = read(editable);
            if (samePixels(fallback.get(), second.get())) {
                throw std::runtime_error("Fallback material was not displayed");
            }
            SDL_Log("Manual PNG replacement changed native pixels; corrupt replacement produced a registered "
                    "fallback; warm builds=%zu uploads=%zu",
                    stats.builds, stats.mapUploads);
        }
        const auto geological = std::ranges::find_if(doc.authored.paths, [&](const auto& path) {
            return doc.generatorFor(path.id) == SurfaceGenerator::Geological;
        });
        if (geological != doc.authored.paths.end()) {
            const auto id = geological->id;
            auto settings = doc.settings.contains(id) ? doc.settings.at(id) : SurfaceSettings{};
            PainterlyRenderer worker(device, renderer, std::filesystem::path(SDL_GetBasePath()) / "assets",
                                     true);
            // Force an older owner revision into the shared map worker, then replace it
            // before publication. This readback exercises the same pending/ready loop as Foundry.
            if (!worker.draw(objects, camera, view, {}).pending) {
                throw std::runtime_error("Missing cold worker request");
            }
            const auto start = SDL_GetTicksNS();
            settings.variant = settings.variant.value_or(doc.authored.seed) + 1;
            session.configureSurface(id, settings);
            refresh();
            const double editMs = since(start);
            auto state = worker.draw(objects, camera, view, {});
            while (state.pending && since(start) < 15000.) {
                if (worker.hasReadyMaps()) {
                    state = worker.draw(objects, camera, view, {});
                } else {
                    SDL_Delay(1);
                }
            }
            if (state.pending) {
                throw std::runtime_error("Latest geological revision did not publish");
            }
            const double publishedMs = since(start);
            auto published = read(worker), expected = read(reference);
            if (!samePixels(published.get(), expected.get())) {
                throw std::runtime_error("Worker published a superseded geological field");
            }
            SDL_Log("Async geological replacement matched synchronous pixels; edit %.3f ms; cold publication "
                    "%.3f ms",
                    editMs, publishedMs);
        }
    }
    foundry::checkSdl(SDL_WaitForGPUIdle(device), "Drain final window frame");
}
} // namespace
int main(int argc, char** argv) {
    if (argc < 3 || argc > 5) {
        return 2;
    }
    try {
        foundry::checkSdl(SDL_Init(SDL_INIT_VIDEO), "Start window pacing");
        run(argv[1], std::stoi(argv[2]), argc >= 4 ? argv[3] : nullptr, argc == 5 ? argv[4] : nullptr);
        SDL_Quit();
    } catch (const std::exception& e) {
        SDL_Log("%s", e.what());
        SDL_Quit();
        return 1;
    }
    return 0;
}
