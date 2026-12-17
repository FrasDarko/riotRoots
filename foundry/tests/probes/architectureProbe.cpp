#include "graphics/graphics.hpp"
#include "prkos/level/constructionIslands.hpp"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <nlohmann/json.hpp>
#include <sys/resource.h>

namespace {
using namespace prkos;
using namespace prkos::paint;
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
// Offline sampled facade coverage at the same Full HD reference camera. This measures geometry,
// including the entrance stencil. It deliberately makes no inference about fragment scheduling.
void coverage(const std::filesystem::path& input, const std::filesystem::path& output) {
    std::ifstream file(input);
    const Json samples = Json::parse(file);
    const auto catalog =
        loadCatalog(std::filesystem::path(SDL_GetBasePath()) / "assets/materials/catalog.json");
    constexpr Viewport view{1920, 1080, 1920, 1080};
    constexpr int step = 8, columns = view.pixelWidth / step, rows = view.pixelHeight / step;
    std::ofstream csv(output);
    csv.exceptions(std::ios::failbit | std::ios::badbit);
    csv << "case,sample_sites,covered_sites,shaded_triangle_hits,multiple_facades,glass_hits,wall_hits,"
           "stencil_triangle_hits\n";
    for (auto name : {"07-radionica-37", "rear", "connection"}) {
        auto doc = LevelDocument::parse(samples.at(name).at("doc").dump());
        ConstructionIslands islands;
        islands.update(doc);
        const auto camera = referenceCamera(doc, view);
        std::vector<unsigned> owners(columns * rows);
        unsigned shaded = 0, glass = 0, wall = 0, stencil = 0;
        for (const auto& object : instances(islands, doc)) {
            if (!object.facade) {
                continue;
            }
            const auto mesh = prepareFacade(*object.facade, catalog);
            std::vector<unsigned char> mask(owners.size()), covered(owners.size());
            auto walk = [&](unsigned first, unsigned count, auto hit) {
                for (unsigned i = first; i < first + count; i += 3) {
                    auto vertex = [&](unsigned j) {
                        const auto& v = mesh.vertices[i + j];
                        return camera.project({mesh.origin.x + v.x, mesh.origin.y + v.y}, view);
                    };
                    auto a = vertex(0), b = vertex(1), c = vertex(2);
                    auto edge = [](PixelPoint p, PixelPoint q, PixelPoint sample) {
                        return (q.x - p.x) * (sample.y - p.y) - (q.y - p.y) * (sample.x - p.x);
                    };
                    const auto area = edge(a, b, c);
                    if (area == 0) {
                        continue;
                    }
                    if (area < 0) {
                        std::swap(b, c);
                    }
                    auto inside = [&](auto p, auto q, auto sample) {
                        const auto side = edge(p, q, sample);
                        return side > 0 || (side == 0 && (p.y < q.y || (p.y == q.y && p.x > q.x)));
                    };
                    // Test one centre per 8 x 8 block; the half-open edge rule counts shared seams once.
                    int left = std::max(0, int(std::floor(std::min({a.x, b.x, c.x}) / step)));
                    int right = std::min(columns - 1, int(std::ceil(std::max({a.x, b.x, c.x}) / step)));
                    int top = std::max(0, int(std::floor(std::min({a.y, b.y, c.y}) / step)));
                    int bottom = std::min(rows - 1, int(std::ceil(std::max({a.y, b.y, c.y}) / step)));
                    for (int y = top; y <= bottom; ++y) {
                        for (int x = left; x <= right; ++x) {
                            PixelPoint sample{x * step + 3.5, y * step + 3.5};
                            if (inside(a, b, sample) && inside(b, c, sample) && inside(c, a, sample)) {
                                hit(y * columns + x);
                            }
                        }
                    }
                }
            };
            walk(0, mesh.maskCount, [&](int index) {
                mask[index] ^= 1;
                ++stencil;
            });
            for (const auto& batch : mesh.batches) {
                walk(batch.first, batch.count, [&](int index) {
                    if (mask[index]) {
                        covered[index] = 1;
                        ++shaded;
                        glass += batch.material == Material::Glass;
                        wall += batch.material == Material::Wall;
                    }
                });
            }
            for (size_t i = 0; i < owners.size(); ++i) {
                owners[i] += covered[i];
            }
        }
        csv << name << ',' << owners.size() << ','
            << std::count_if(owners.begin(), owners.end(), [](unsigned n) { return n > 0; }) << ',' << shaded
            << ',' << std::count_if(owners.begin(), owners.end(), [](unsigned n) { return n > 1; }) << ','
            << glass << ',' << wall << ',' << stencil << '\n';
    }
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
        if (std::string_view(argv[1]) == "coverage") {
            coverage(argv[2], argv[3]);
            return 0;
        }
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
