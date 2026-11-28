#include "../apps/foundry/graphics.hpp"
#include "riot/constructionIslands.hpp"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <nlohmann/json.hpp>
#include <sys/resource.h>

namespace {
using namespace riot;
using namespace riot::paint;
using foundry::checkSdl;
using Json = nlohmann::json;
double milliseconds(Uint64 since) {
    return double(SDL_GetTicksNS() - since) / 1e6;
}
Camera referenceCamera(const LevelDocument& doc, Viewport v) {
    // frameBounds in the locked 4.6.1 gallery: a fixed 7 m floor, 3 m lateral margins and 82% occupancy.
    double left = INFINITY, right = -INFINITY, top = INFINITY;
    auto add = [&](WorldPoint p) {
        left = std::min(left, p.x);
        right = std::max(right, p.x);
        top = std::min(top, p.y);
    };
    for (const auto& p : doc.authored.paths) {
        for (auto q : p.points) {
            add(q);
        }
    }
    for (const auto& r : doc.regions) {
        add({r.bounds.left, r.bounds.top});
        add({r.bounds.right, r.bounds.bottom});
    }
    left -= 3;
    right += 3;
    top -= 2;
    constexpr double bottom = 7;
    Camera camera{{(left + right) / 2, (top + bottom) / 2}, 1};
    const double ppm = std::min(4 * std::min(v.pixelWidth / 37.5, v.pixelHeight / 13.75),
                                .82 * std::min(v.pixelWidth / std::max(2., right - left + 2),
                                               v.pixelHeight / std::max(4., bottom - top + 2)));
    camera.zoom = ppm / camera.pixelsPerMeter(v);
    return camera;
}
auto instances(const ConstructionIslands& islands, const LevelDocument& doc) {
    std::vector<Instance> scene;
    for (const auto& [key, a] : islands.architectureSites()) {
        appendArchitecture(scene, a.plan);
    }
    for (const auto& [key, a] : islands.assemblies()) {
        auto it = doc.settings.find(key);
        scene.push_back({a.world, it != doc.settings.end() && it->second.rear, {}, 1, {}, a.landingFinishes});
    }
    return scene;
}
void capture(SDL_Renderer* renderer, const std::filesystem::path& output) {
    foundry::SdlOwner<SDL_Surface, SDL_DestroySurface> pixels(SDL_RenderReadPixels(renderer, nullptr));
    checkSdl(bool(pixels), "Read verification target");
    checkSdl(SDL_SavePNG(pixels.get(), output.c_str()), "Write verification frame");
}
void run(std::string_view mode, const std::filesystem::path& input, const std::filesystem::path& out,
         const std::filesystem::path& independent) {
    const bool gallery = mode == "gallery", source = mode == "source";
    const bool images = gallery || source;
    const int width = images ? 900 : 1920, height = images ? 560 : 1080;
    foundry::SdlOwner<SDL_Window, SDL_DestroyWindow> window(
        SDL_CreateWindow("Foundry architecture verification", width, height, 0));
    checkSdl(bool(window), "Create verification window");
    foundry::Graphics graphics(window.get());
    auto* renderer = graphics.drawTarget();
    checkSdl(graphics.gpuDevice() != nullptr, "Require hardware GPU");
    const auto assets = std::filesystem::path(SDL_GetBasePath()) / "assets";
    PainterlyRenderer painter(graphics.gpuDevice(), renderer, assets, false,
                              source ? DrawLayout::Source : DrawLayout::Optimized);
    int drawableWidth{}, drawableHeight{};
    checkSdl(SDL_GetRenderOutputSize(renderer, &drawableWidth, &drawableHeight),
             "Measure verification drawable");
    if (drawableWidth != width || drawableHeight != height) {
        throw std::runtime_error("Verification drawable differs from the requested pixel dimensions");
    }
    Viewport view{width, height, width, height};
    std::ifstream file(input);
    Json samples = Json::parse(file);
    if (!independent.empty()) {
        std::ifstream yard(independent);
        samples["independent"]["doc"] = Json::parse(yard);
    }
    std::filesystem::create_directories(out);
    std::ofstream csv;
    if (!images) {
        csv.open(out / "frames.csv");
        csv.exceptions(std::ios::failbit | std::ios::badbit);
        csv << "case,enabled,index,edit,update_ms,primary,sites,reuse,roof_build,roof_reuse,spatial_ms,"
               "organization_ms,attachment_ms,roof_ms,infill_ms,boundary_ms,mask_ms,uv_ms,layout_ms,upload_"
               "ms,decode_ms,encode_ms,submit_ms,fence_wait_ms,draw_ms,present_ms,full_ms,draws,vertices,"
               "mesh_build,mesh_bytes,index_bytes,texture_bytes,target_bytes,rss_kib\n";
    }
    for (const auto& [name, entry] : samples.items()) {
        if (images && !name.ends_with("-37") && name != "rear" && name != "sky" && name != "passage" &&
            name != "connection") {
            continue;
        }
        if (!images && name != "07-radionica-37" && name != "rear" && name != "independent") {
            continue;
        }
        const auto original = LevelDocument::parse(entry.at("doc").dump());
        for (int enabled = images ? 1 : 0; enabled <= 1; ++enabled) {
            LevelDocument doc = original;
            if (!enabled) {
                doc.regions.clear();
                doc.fieldCorrections.clear();
            }
            ConstructionIslands islands;
            auto camera = referenceCamera(original, view);
            organic::Id field;
            bool forced = false;
            const auto baseline = camera;
            for (int i = 0; i < (images ? 2 : 121); ++i) {
                const auto begin = SDL_GetTicksNS();
                bool edit = i == 0 || (!images && i % 6 == 0);
                UpdateStats update{};
                double updateMs = 0;
                if (edit) {
                    if (!field.empty()) {
                        forced = !forced;
                        if (forced) {
                            doc.fieldCorrections[field] = "solid";
                        } else {
                            doc.fieldCorrections.erase(field);
                        }
                    }
                    update = islands.update(doc);
                    updateMs = milliseconds(begin);
                    if (field.empty()) {
                        for (const auto& [key, site] : islands.architectureSites()) {
                            for (const auto& h : site.plan->buildings) {
                                if (!h.panels.empty()) {
                                    field = h.panels.front().id;
                                    break;
                                }
                            }
                            if (!field.empty()) {
                                break;
                            }
                        }
                    }
                }
                auto scene = instances(islands, doc);
                camera = baseline;
                if (images && i == 1) {
                    camera.zoom *= 2.6;
                }
                if (!images) {
                    camera.center.x += 3 * std::sin(i * .06);
                    camera.zoom *= 1 + .2 * std::sin(i * .04);
                }
                checkSdl(SDL_SetRenderDrawColor(renderer, 18, 27, 33, 255) && SDL_RenderClear(renderer),
                         "Clear verification target");
                const auto draw = SDL_GetTicksNS();
                const auto stats = painter.draw(scene, camera, view, {}, true);
                double drawMs = milliseconds(draw);
                if (images) {
                    capture(renderer, out / (name + (i ? "-close.png" : ".png")));
                }
                const auto present = SDL_GetTicksNS();
                checkSdl(SDL_RenderPresent(renderer), "Present architecture");
                const auto presentMs = milliseconds(present);
                if (!images) {
                    rusage usage{};
                    getrusage(RUSAGE_SELF, &usage);
                    auto a = update.architecture;
                    csv << name << ',' << enabled << ',' << i << ',' << edit << ',' << updateMs << ','
                        << update.generated << ',' << a.generated << ',' << a.reused << ',' << a.framesBuilt
                        << ',' << a.framesReused << ',' << a.spatialMs << ',' << a.organizationMs << ','
                        << a.attachmentMs << ',' << a.frameMs << ',' << a.infillMs << ',' << a.boundaryMs
                        << ',' << stats.maskMs << ',' << stats.uvMs << ',' << stats.layoutMs << ','
                        << stats.uploadMs << ',' << stats.decodeMs << ',' << stats.encodeMs << ','
                        << stats.submitMs << ',' << stats.fenceMs << ',' << drawMs << ',' << presentMs << ','
                        << milliseconds(begin) << ',' << stats.draws << ',' << stats.vertices << ','
                        << stats.builds << ',' << stats.meshBytes << ',' << stats.indexBytes << ','
                        << stats.textureBytes << ',' << stats.targetBytes << ',' << usage.ru_maxrss << '\n';
                }
            }
        }
    }
}
} // namespace
int main(int argc, char** argv) {
    if (argc != 4 && argc != 5) {
        return 2;
    }
    try {
        checkSdl(SDL_Init(SDL_INIT_VIDEO), "Initialize video");
        run(argv[1], argv[2], argv[3], argc == 5 ? argv[4] : "");
        SDL_Quit();
    } catch (const std::exception& e) {
        SDL_Log("%s", e.what());
        SDL_Quit();
        return 1;
    }
    return 0;
}
