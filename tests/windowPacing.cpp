#include "../apps/foundry/editSession.hpp"
#include "../apps/foundry/lab.hpp"
#include <cmath>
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
void run(const std::filesystem::path& file, int frames) {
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
    session.replace(yard());
    const auto initial = session.document().authored.paths.front();
    std::vector<Instance> objects;
    auto refresh = [&]() {
        objects.clear();
        for (const auto& [key, island] : session.islands().assemblies()) {
            objects.push_back({island.world, false});
        }
        if (objects.size() != 16) {
            throw std::runtime_error("Expected 16 unique connected assemblies");
        }
    };
    refresh();
    const auto catalog =
        loadCatalog(std::filesystem::path(SDL_GetBasePath()) / "assets/materials/catalog.json");
    auto countVertices = [&]() {
        size_t total = 0;
        for (const auto& object : objects) {
            total += prepareMesh(*object.world, catalog).vertices.size();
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
        if (i % 360 < 90) {
            camera.center = {420, 1};
            camera.zoom = .016;
        } else if (i % 360 < 180) {
            camera.center.x = 20 + (i % 360 - 90) * 9.2;
            camera.zoom = .22;
        }
        if (i % 90 == 45) {
            auto points = initial.points;
            points.front().y += (i / 90) % 2 == 0 ? .25 : -.2;
            session.reshape(initial.id, std::move(points));
            refresh();
            editMs = since(start);
            generated = session.stats().generated;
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
    foundry::checkSdl(SDL_WaitForGPUIdle(device), "Drain final window frame");
}
} // namespace
int main(int argc, char** argv) {
    if (argc != 3) {
        return 2;
    }
    try {
        foundry::checkSdl(SDL_Init(SDL_INIT_VIDEO), "Start window pacing");
        run(argv[1], std::stoi(argv[2]));
        SDL_Quit();
    } catch (const std::exception& e) {
        SDL_Log("%s", e.what());
        SDL_Quit();
        return 1;
    }
    return 0;
}
