#include "labs/lab.hpp"
#include "prkos/level/constructionIslands.hpp"
#include "prkos/procgen/structure/sections.hpp"
#include "prkos/render/painterlyRenderer.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
namespace {
using namespace prkos;
using namespace prkos::paint;
using foundry::checkSdl;
using World = std::shared_ptr<const organic::Structure>;
World example(char letter) {
    return std::make_shared<const organic::Structure>(
        organic::generate(foundry::exampleInput(letter - 'A', 37)));
}
World isolated() {
    const auto world = example('A');
    auto part = std::find_if(world->parts.begin(), world->parts.end(),
                             [](const auto& p) { return !p.holes.empty(); });
    if (part == world->parts.end()) {
        throw std::runtime_error("Expected a pierced approved casting");
    }
    auto result = std::make_shared<organic::Structure>();
    result->parts.push_back(*part);
    result->contours.push_back(part->outline);
    result->contours.insert(result->contours.end(), part->holes.begin(), part->holes.end());
    SDL_Log("proof owner=%s holes=%zu guide=%zu", idText(part->id).c_str(), part->holes.size(),
            part->guide.size());
    return result;
}
Camera fit(std::span<const Instance> scene, const Viewport& view) {
    double left = 1e30, right = -left, top = left, bottom = right;
    for (const auto& obj : scene) {
        for (const auto& ring : obj.world->contours) {
            for (auto p : ring) {
                left = std::min(left, p.x);
                right = std::max(right, p.x);
                top = std::min(top, p.y);
                bottom = std::max(bottom, p.y);
            }
        }
    }
    Camera camera{{(left + right) * .5, (top + bottom) * .5}, 1};
    camera.zoom = std::min(view.pixelWidth * .88 / (right - left), view.pixelHeight * .82 / (bottom - top)) /
                  camera.pixelsPerMeter(view);
    return camera;
}
void capture(SDL_Renderer* r, PainterlyRenderer& painter, std::span<const Instance> objects, Camera camera,
             Viewport view, Appearance look, const std::filesystem::path& name) {
    foundry::SdlOwner<SDL_Texture, SDL_DestroyTexture> image(SDL_CreateTexture(
        r, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET, view.pixelWidth, view.pixelHeight));
    checkSdl(SDL_SetRenderTarget(r, image.get()), "Select capture target");
    SDL_SetRenderDrawColor(r, 18, 27, 33, 255);
    SDL_RenderClear(r);
    painter.draw(objects, camera, view, look);
    foundry::SdlOwner<SDL_Surface, SDL_DestroySurface> pixels(SDL_RenderReadPixels(r, nullptr));
    checkSdl(bool(pixels), "Read inspection pixels");
    checkSdl(SDL_SavePNG(pixels.get(), name.string().c_str()), "Write diagnostic image");
    checkSdl(SDL_SetRenderTarget(r, nullptr), "Restore window");
}

Camera galleryCamera(const organic::Structure& world, const Viewport& view, bool close) {
    WorldPoint center{};
    double ppm = std::min(view.pixelWidth / 18., view.pixelHeight / 9.5);
    if (close) {
        // Legacy mount-detail framing prefers the first mounted band, falling back to the first foot.
        std::optional<WorldPoint> foot;
        for (const auto& part : world.parts) {
            if (part.kind != "trunk") {
                continue;
            }
            const auto root = part.guide.front(), tip = part.guide.back();
            if (!foot) {
                foot = WorldPoint{root.x, root.y - .31};
            }
            double first = -1e30;
            for (const auto& node : world.graph.nodes) {
                auto p = node.position;
                if (node.kind == "junction" && std::abs(p.x - root.x) < .001 && root.y - p.y > 1 &&
                    p.y - tip.y > .55) {
                    first = std::max(first, p.y);
                }
            }
            if (first > -1e29) {
                foot = WorldPoint{root.x, first + .35};
                break;
            }
        }
        center = foot.value();
        ppm = std::min({view.pixelWidth / 2.8, view.pixelHeight / 1.7, 460.});
    } else {
        const auto& path = *std::find_if(world.gameplay.begin(), world.gameplay.end(), [&](const auto& p) {
            return std::find(world.built.begin(), world.built.end(), p.id) != world.built.end();
        });
        for (double fraction : {.5, .42, .58, .33, .67, .24, .76, .15, .85}) {
            const double x = std::lerp(path.points.front().x, path.points.back().x, fraction);
            const double y = organic::profile(path, x);
            std::array body{organic::Bounds{x - .19, x + .19, y - 1.75, y - .35}};
            if (fraction == .5) {
                center = {x, y - .55};
            }
            if (std::none_of(world.parts.begin(), world.parts.end(),
                             [&](const auto& part) { return organic::blocked(part.outline, body); })) {
                center = {x, y - .55};
                break;
            }
        }
    }
    Camera camera{center, 1};
    camera.zoom = ppm / camera.pixelsPerMeter(view);
    return camera;
}
void recordCamera(const std::filesystem::path& path, const Camera& camera, const Viewport& view) {
    std::ofstream metadata(path);
    metadata.precision(17);
    metadata << camera.center.x << " " << camera.center.y << " " << camera.pixelsPerMeter(view) << "\n";
}
void gallery(foundry::Graphics& graphics, PainterlyRenderer& renderer, const std::filesystem::path& folder) {
    const Viewport view{900, 600, 900, 600};
    for (char exampleId : std::string("ADEFI")) {
        const std::array objects{Instance{example(exampleId), false}};
        for (bool close : {false, true}) {
            auto camera = galleryCamera(*objects.front().world, view, close);
            recordCamera(folder / (std::string(1, exampleId) + (close ? "-detail.txt" : "-play.txt")), camera,
                         view);
            for (bool right : {false, true}) {
                Appearance look;
                if (right) {
                    look.perspective.sunDeg *= -1;
                }
                const auto name = std::string(1, exampleId) + (close ? "-detail" : "-play") +
                                  (right ? "-right.png" : "-left.png");
                capture(graphics.drawTarget(), renderer, objects, camera, view, look, folder / name);
            }
        }
        capture(graphics.drawTarget(), renderer, objects, fit(objects, view), view, {},
                folder / (std::string(1, exampleId) + "-whole.png"));
    }
}
void benchmark(foundry::Graphics& graphics, const std::filesystem::path& folder) {
    std::ofstream csv(folder / "frames.csv");
    csv << "case,width,height,operation,mask_ms,uv_ms,decode_ms,upload_ms,frame_ms,fence_ms,mesh_bytes,map_"
           "bytes,target_bytes,builds,reused,draws,visible,texture_uploads,loop_ms\n";
    const std::filesystem::path assets = std::filesystem::path(SDL_GetBasePath()) / "assets";
    for (char letter : std::string("AED")) {
        auto world = example(letter);
        for (int width : {640, 1280}) {
            Viewport view{width, width * 5 / 8, width, width * 5 / 8};
            std::array scene{Instance{world, false}};
            for (int round = 0; round < 5; ++round) {
                auto camera = fit(scene, view);
                PainterlyRenderer renderer(graphics.gpuDevice(), graphics.drawTarget(), assets);
                auto sample = [&](const char* op, Appearance appearance) {
                    const auto start = SDL_GetTicksNS();
                    auto m = renderer.draw(scene, camera, view, appearance, true);
                    checkSdl(SDL_FlushRenderer(graphics.drawTarget()), "Submit benchmark composition");
                    const double loopMs = double(SDL_GetTicksNS() - start) / 1e6;
                    csv << letter << ',' << width << ',' << view.pixelHeight << ',' << op << ',' << m.maskMs
                        << ',' << m.uvMs << ',' << m.decodeMs << ',' << m.uploadMs << ',' << m.frameMs << ','
                        << m.fenceMs << ',' << m.meshBytes << ',' << m.textureBytes << ',' << m.targetBytes
                        << ',' << m.builds << ',' << m.reused << ',' << m.draws << ',' << m.visible << ','
                        << m.mapUploads << ',' << loopMs << "\n";
                    if (std::string_view(op) != "cold" &&
                        (m.builds || m.reused != 1 || m.uploadMs || m.decodeMs)) {
                        throw std::runtime_error("Unexpected static resource invalidation");
                    }
                };
                sample("cold", {});
                if (round == 0) {
                    for (int i = 0; i < 100; ++i) {
                        sample("static", {});
                        camera.center.x += .025;
                        sample("pan", {});
                        camera.zoom *= 1.006;
                        sample("zoom", {});
                        Appearance look;
                        look.perspective.sunDeg = i % 2 ? -40 : 40;
                        sample("light", look);
                    }
                }
            }
        }
    }
}
void cacheVerification(foundry::Graphics& graphics, PainterlyRenderer& renderer,
                       const std::filesystem::path& folder) {
    LevelDocument doc;
    doc.authored = foundry::exampleInput(0, 37);
    auto remote = doc.authored.paths[0];
    remote.id = u"Remote";
    for (auto& p : remote.points) {
        p.x += 40;
    }
    doc.authored.paths.push_back(remote);
    doc.authored.anchors.push_back({u"RemoteFoot", {40, 6.4}});
    doc.settings[remote.id].rear = true;
    ConstructionIslands islands;
    islands.update(doc);
    auto instances = [&] {
        std::vector<Instance> objects;
        for (const auto& [id, assembly] : islands.assemblies()) {
            objects.push_back({assembly.world, id == remote.id});
        }
        return objects;
    };
    auto objects = instances();
    const auto saved = doc.serialize();
    Viewport view{900, 600, 900, 600};
    auto camera = fit(objects, view);
    auto frame = [&](Appearance look = {}) {
        auto m = renderer.draw(objects, camera, view, look, true);
        checkSdl(SDL_FlushRenderer(graphics.drawTarget()), "Flush verification composition");
        return m;
    };
    if (frame().builds != 2) {
        throw std::runtime_error("Expected two independent uploads");
    }
    const auto initialCenter = camera.center;
    camera.center.x += 2000;
    const auto hidden = frame();
    if (hidden.visible || hidden.draws || hidden.builds || hidden.mapUploads) {
        throw std::runtime_error("Invisible structures reached the GPU");
    }
    camera.center = initialCenter;
    camera.zoom *= 1.4;
    camera.center.y += 1.;
    view.pixelWidth += 1;
    Appearance material;
    material.relief = 0;
    auto unchanged = frame(material);
    if (unchanged.reused != 2 || unchanged.builds || unchanged.uploadMs || doc.serialize() != saved) {
        throw std::runtime_error("Material or navigation changed structural data");
    }
    doc.authored.paths.front().points.front().y += .1;
    auto update = islands.update(doc);
    objects = instances();
    auto local = frame();
    if (local.builds != 1 || local.reused != 1 || update.generated != 1) {
        throw std::runtime_error("Local renderer invalidation failed");
    }

    for (auto& p : doc.authored.paths.back().points) {
        p.x -= 40;
        p.y -= 1.;
    }
    doc.authored.anchors.back().position.x -= 40;
    doc.settings[remote.id].rear = true;
    islands.update(doc);
    objects = instances();
    camera = fit(objects, view);
    capture(graphics.drawTarget(), renderer, objects, camera, view, {}, folder / "two-planes.png");
    std::reverse(objects.begin(), objects.end());
    capture(graphics.drawTarget(), renderer, objects, camera, view, {}, folder / "two-planes-reversed.png");
    objects.clear();
    islands = {};
    if (frame().meshBytes) {
        throw std::runtime_error("Removed geometry still allocated");
    }
}
void verifyBackgroundLoading(foundry::Graphics& graphics) {
    const auto assets = std::filesystem::path(SDL_GetBasePath()) / "assets";
    PainterlyRenderer renderer(graphics.gpuDevice(), graphics.drawTarget(), assets, true);
    std::vector<Instance> objects{{example('A'), false}};
    std::weak_ptr<const organic::Structure> original = objects.front().world;
    const Viewport view{480, 300, 480, 300};
    auto camera = fit(objects, view);
    auto home = camera.center;
    auto draw = [&] {
        auto stats = renderer.draw(objects, camera, view, {});
        checkSdl(SDL_FlushRenderer(graphics.drawTarget()), "Flush worker verification frame");
        return stats;
    };
    camera.center.x += 1000;
    auto unseen = draw();
    if (unseen.pending || unseen.builds || unseen.draws || unseen.textureBytes) {
        throw std::runtime_error("Cold invisible island allocated draw resources");
    }
    camera.center = home;
    if (!draw().pending) {
        throw std::runtime_error("First visible frame blocked on material decoding");
    }
    // Remove the original while its immutable material job runs, then display a different island.
    objects.clear();
    draw();
    if (!original.expired()) {
        throw std::runtime_error("Background loading retained obsolete geometry");
    }
    objects.push_back({example('E'), false});
    camera = fit(objects, view);
    const auto start = SDL_GetTicks();
    auto latest = draw();
    while (latest.pending && SDL_GetTicks() - start < 30000) {
        SDL_Delay(4);
        latest = draw();
    }
    if (latest.pending || latest.visible != 1 || latest.draws <= 2 || !latest.textureBytes) {
        throw std::runtime_error("Latest visible island never received its material pass");
    }
}
void seamInspection(foundry::Graphics& graphics, PainterlyRenderer& renderer,
                    const std::array<Instance, 1>& scene, const std::filesystem::path& folder) {
    const auto catalog =
        loadCatalog(std::filesystem::path(SDL_GetBasePath()) / "assets/materials/catalog.json");
    const auto mesh = prepareMesh(*scene.front().world, catalog);
    const double period = catalog[size_t(Material::Brass)].sizeM.x;
    // Aim at a known full-period boundary on the shallow brass crown of a real approved casting.
    for (const auto& batch : mesh.batches) {
        if (batch.material != Material::Brass) {
            continue;
        }
        for (size_t i = batch.first; i < batch.first + batch.count; i += 6) {
            const auto a = mesh.vertices[i], b = mesh.vertices[i + 1], d = mesh.vertices[i + 5];
            const double wrap = period * std::ceil((a.u + .006) / period);
            if (b.u <= wrap + .006 || std::abs(a.slope) > .08 || a.v <= 0) {
                continue;
            }
            const double t = (wrap - a.u) / (b.u - a.u);
            WorldPoint center{mesh.origin.x + std::lerp(a.x, b.x, t) + (d.x - a.x) * .5,
                              mesh.origin.y + std::lerp(a.y, b.y, t) + (d.y - a.y) * .5};
            Viewport view{320, 200, 320, 200};
            Camera camera{center, 1};
            camera.zoom = 1250 / camera.pixelsPerMeter(view);
            capture(graphics.drawTarget(), renderer, scene, camera, view, {View::Normal},
                    folder / "wrap-normal.png");
            Appearance grazing;
            grazing.perspective.sunDeg = Perspective::maximumSunDeg;
            capture(graphics.drawTarget(), renderer, scene, camera, view, grazing,
                    folder / "wrap-grazing.png");
            return;
        }
    }
    throw std::runtime_error("No exposed brass period found");
}
void authoredGallery(foundry::Graphics& graphics, PainterlyRenderer& renderer,
                     const std::filesystem::path& folder, const std::filesystem::path& file) {
    auto document = LevelDocument::load(file);
    ConstructionIslands islands;
    islands.update(document);
    std::vector<Instance> objects;
    for (const auto& [id, assembly] : islands.assemblies()) {
        auto setting = document.settings.find(id);
        objects.push_back({assembly.world, setting != document.settings.end() && setting->second.rear});
    }
    const Viewport view{900, 600, 900, 600};
    capture(graphics.drawTarget(), renderer, objects, fit(objects, view), view, {},
            folder / "yard-whole.png");
    for (bool close : {false, true}) {
        auto camera = galleryCamera(*objects.front().world, view, close);
        recordCamera(folder / (close ? "yard-detail.txt" : "yard-play.txt"), camera, view);
        capture(graphics.drawTarget(), renderer, objects, camera, view, {},
                folder / (close ? "yard-detail.png" : "yard-play.png"));
    }
}
void run(const std::filesystem::path& folder, std::string_view operation, const char* level) {
    foundry::SdlOwner<SDL_Window, SDL_DestroyWindow> window(
        SDL_CreateWindow("Foundry material verification", 800, 500, SDL_WINDOW_HIDDEN));
    checkSdl(bool(window), "Create verification window");
    foundry::Graphics graphics(window.get());
    if (!graphics.gpuDevice()) {
        throw std::runtime_error("GPU verification requires SDL GPU");
    }
    PainterlyRenderer renderer(graphics.gpuDevice(), graphics.drawTarget(),
                               std::filesystem::path(SDL_GetBasePath()) / "assets");
    std::filesystem::create_directories(folder);
    if (operation == "gallery") {
        gallery(graphics, renderer, folder);
        cacheVerification(graphics, renderer, folder);
        verifyBackgroundLoading(graphics);
        if (level) {
            authoredGallery(graphics, renderer, folder, level);
        }
    } else if (operation == "bench") {
        benchmark(graphics, folder);
    } else if (operation == "proof") {
        const std::array scene{Instance{isolated(), false}};
        seamInspection(graphics, renderer, scene, folder);
        for (int size : {480, 900}) {
            Viewport view{size, size / 2, size, size / 2};
            auto camera = fit(scene, view);
            for (int mode = 0; mode < int(View::Count); ++mode) {
                capture(graphics.drawTarget(), renderer, scene, camera, view, {static_cast<View>(mode)},
                        folder / ("proof-" + std::to_string(size) + "-" + std::to_string(mode) + ".png"));
            }
            camera.zoom *= 1.75;
            capture(graphics.drawTarget(), renderer, scene, camera, view, {},
                    folder / ("zoom-" + std::to_string(size) + ".png"));
            std::ofstream meta(folder / ("projection-" + std::to_string(size) + ".txt"));
            camera.zoom /= 1.75;
            meta.precision(17);
            meta << camera.center.x << " " << camera.center.y << " " << camera.pixelsPerMeter(view) << "\n";
        }
        std::ofstream rings(folder / "contours.txt");
        rings.precision(17);
        for (const auto& ring : scene[0].world->contours) {
            rings << ring.size() << "\n";
            for (auto p : ring) {
                rings << p.x << " " << p.y << "\n";
            }
        }
    } else {
        throw std::invalid_argument("Expected proof, gallery or bench");
    }
}
} // namespace
int main(int argc, char** argv) {
    if (argc < 3 || argc > 4) {
        return 2;
    }
    try {
        checkSdl(SDL_Init(SDL_INIT_VIDEO), "Initialize verification video");
        run(argv[2], argv[1], argc == 4 ? argv[3] : nullptr);
        SDL_Quit();
        return 0;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "%s\n", e.what());
        SDL_Quit();
        return 1;
    }
}
