// Paints a terrain description to a PNG with the terrain painter (prkosEngine/procgen/terrainPaint).
// A hand tool for looking at the painter's output.  terrain_paint_probe --help
#include "pipelineSupport.hpp"

#include "prkos/procgen/terrain/build.hpp"
#include "prkos/procgen/terrain/description.hpp"
#include "prkos/procgen/terrain/palette.hpp"
#include "prkos/procgen/terrain/scene.hpp"
#include "prkos/procgen/terrainPaint/painter.hpp"

#include <SDL3/SDL.h>
#include <nlohmann/json.hpp>

#include <chrono>
#include <cstring>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>

using namespace prkos::terrain;

namespace {
const char* const usage =
    "usage: terrain_paint_probe <description.json | golden case.json> [options]\n"
    "  --material <dir>      material pack: material.jsonc (+ its detail image)   "
    "[assets/materials/terrain/gen]\n"
    "  --out <file.png>      output picture                                       [terrain.png]\n"
    "  --scale <s>           pixels per world unit                                [1]\n"
    "  --view <x y w h>      world rectangle to paint                             [the whole world]\n"
    "  --mode <m>            material | clay | parts | mask                       [material]\n"
    "  --ochre               a golden case generated again from its input in the OchreV1 look\n"
    "  --palette <name>      OchreV1: ochre | slate | terracotta | olive          [ochre]\n"
    "  --mask <view>         OchreV1, mode mask: compactness | zones | openings | depth | pigment | "
    "exposure | erosion |\n"
    "                        peel-kind | peel-distance | peel-height | normal | albedo  [pigment]\n"
    "  --peel <0..1>         OchreV1: how often the outer layer of the rock has broken away  [0.2]\n"
    "  --light <angle>       angle of the light from the vertical, + = from the left   [25]\n"
    "  --background <r g b>  composite over this colour (default: keep the alpha)\n"
    "  --tiles <n>           paint as n x n tiles and stitch them (to look for seams)  [1]\n"
    "  --baked               use the procedurally baked detail texture instead of the pack's image\n"
    "  --repeat <n>          paint n times and print the fastest time            [1]\n"
    "  --surface             paint the tiles' surface instead (to time it; the picture stays empty)\n";

std::string readText(const std::string& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        throw std::runtime_error("cannot read " + path);
    }
    std::ostringstream text;
    text << file.rdbuf();
    return text.str();
}
paint::Texture loadPng(const std::string& path) {
    SDL_Surface* loaded = SDL_LoadPNG(path.c_str());
    if (!loaded) {
        throw std::runtime_error("cannot load " + path + ": " + SDL_GetError());
    }
    SDL_Surface* rgba = SDL_ConvertSurface(loaded, SDL_PIXELFORMAT_RGBA32);
    SDL_DestroySurface(loaded);
    if (!rgba) {
        throw std::runtime_error("cannot convert " + path + ": " + SDL_GetError());
    }
    paint::Texture texture{
        rgba->w, rgba->h,
        std::vector<std::uint8_t>(static_cast<size_t>(rgba->w) * static_cast<size_t>(rgba->h) * 4)};
    for (int y = 0; y < rgba->h; y++) {
        std::memcpy(texture.rgba.data() + static_cast<size_t>(y) * static_cast<size_t>(rgba->w) * 4,
                    static_cast<const std::uint8_t*>(rgba->pixels) +
                        static_cast<size_t>(y) * static_cast<size_t>(rgba->pitch),
                    static_cast<size_t>(rgba->w) * 4);
    }
    SDL_DestroySurface(rgba);
    return texture;
}
} // namespace

int main(int argc, char** argv) {
    std::string input, materialDir = "assets/materials/terrain/gen", outPath = "terrain.png",
                       mode = "material", palette = "ochre", mask = "pigment";
    double scale = 1, light = 25, peel = VisualParamsV2{}.peel, view[4] = {0, 0, 0, 0};
    int tiles = 1, repeat = 1, background[3] = {-1, -1, -1};
    bool hasView = false, baked = false, withSurface = false, ochre = false;
    for (int i = 1; i < argc; i++) {
        const std::string arg = argv[i];
        const auto value = [&](int count) {
            if (i + count >= argc) {
                std::cerr << arg << " needs " << count << " value(s)\n" << usage;
                std::exit(2);
            }
            return argv[i + 1];
        };
        if (arg == "--help" || arg == "-h") {
            std::cout << usage;
            return 0;
        } else if (arg == "--material") {
            materialDir = value(1), i++;
        } else if (arg == "--out") {
            outPath = value(1), i++;
        } else if (arg == "--scale") {
            scale = std::atof(value(1)), i++;
        } else if (arg == "--mode") {
            mode = value(1), i++;
        } else if (arg == "--light") {
            light = std::atof(value(1)), i++;
        } else if (arg == "--tiles") {
            tiles = std::max(1, std::atoi(value(1))), i++;
        } else if (arg == "--repeat") {
            repeat = std::max(1, std::atoi(value(1))), i++;
        } else if (arg == "--ochre") {
            ochre = true;
        } else if (arg == "--palette") {
            palette = value(1), i++;
        } else if (arg == "--mask") {
            mask = value(1), i++;
        } else if (arg == "--peel") {
            peel = std::atof(value(1)), i++;
        } else if (arg == "--baked") {
            baked = true;
        } else if (arg == "--surface") {
            withSurface = true;
        } else if (arg == "--view") {
            value(4);
            for (double& v : view) {
                v = std::atof(argv[++i]);
            }
            hasView = true;
        } else if (arg == "--background") {
            value(3);
            for (int& c : background) {
                c = std::atoi(argv[++i]);
            }
        } else if (!arg.empty() && arg[0] == '-') {
            std::cerr << "unknown option " << arg << '\n' << usage;
            return 2;
        } else {
            input = arg;
        }
    }
    if (input.empty()) {
        std::cerr << usage;
        return 2;
    }
    try {
        // a bare description, or a golden case whose `terrain` member is the description
        const nlohmann::json document = nlohmann::json::parse(readText(input), nullptr, true, true);
        Description terrain =
            fromJson(document.contains("terrain") ? document.at("terrain").dump() : document.dump());
        if (ochre) {
            const terrainTest::json source = terrainTest::json::parse(document.at("input").dump());
            BuildOptions build;
            build.visual = VisualParamsV2{};
            terrain = prkos::terrain::build(layout::generate(terrainTest::readCurves(source.at("curves")),
                                                             terrainTest::readParams(source.at("params"))),
                                            build);
        }
        scene::Options options;
        options.lightAngle = light;
        if (const std::optional<std::uint32_t> id = paletteIndex(palette)) {
            options.look.emplace().paletteId = *id;
            options.look->peel = peel;
        } else {
            throw std::runtime_error("unknown palette " + palette);
        }
        const scene::Scene sceneData = scene::build(terrain, options);

        const paint::Descriptor descriptor =
            paint::parseDescriptor(readText(materialDir + "/material.jsonc"));
        const paint::Texture detail = descriptor.detail.image && !baked
                                          ? loadPng(materialDir + "/" + *descriptor.detail.image)
                                          : paint::bakeDetail();
        const paint::Texture facets = descriptor.detail.facets.image && !baked
                                          ? loadPng(materialDir + "/" + *descriptor.detail.facets.image)
                                          : paint::bakeFacets();
        const paint::Material material = paint::compile(descriptor, &detail, &facets);
        const auto t0 = std::chrono::steady_clock::now();
        const paint::PreparedScene prepared = paint::prepare(sceneData, &material);
        const double prepareMs =
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();

        if (!hasView) {
            view[2] = terrain.world.width;
            view[3] = terrain.world.height;
        }
        const paint::Mode paintMode = mode == "clay"    ? paint::Mode::Clay
                                      : mode == "parts" ? paint::Mode::Parts
                                      : mode == "mask"  ? paint::Mode::Mask
                                                        : paint::Mode::Material;
        const std::map<std::string, paint::MaskView> views{{"compactness", paint::MaskView::Compactness},
                                                           {"zones", paint::MaskView::Zones},
                                                           {"openings", paint::MaskView::Openings},
                                                           {"depth", paint::MaskView::Depth},
                                                           {"pigment", paint::MaskView::Pigment},
                                                           {"exposure", paint::MaskView::Exposure},
                                                           {"erosion", paint::MaskView::Erosion},
                                                           {"peel-kind", paint::MaskView::PeelKind},
                                                           {"peel-distance", paint::MaskView::PeelDistance},
                                                           {"peel-height", paint::MaskView::PeelHeight},
                                                           {"normal", paint::MaskView::Normal},
                                                           {"albedo", paint::MaskView::Albedo}};
        if (!views.contains(mask)) {
            throw std::runtime_error("unknown mask " + mask);
        }
        const paint::MaskView maskView = views.at(mask);
        // the picture is cut into tiles of whole pixels, so the tiles lie on one pixel lattice
        const int width = std::max(1, static_cast<int>(view[2] * scale + 0.5)),
                  height = std::max(1, static_cast<int>(view[3] * scale + 0.5));
        std::vector<std::uint8_t> picture(static_cast<size_t>(width) * static_cast<size_t>(height) * 4);
        paint::PaintContext context;
        paint::Image tile;
        paint::Surface tileSurface;
        double best = 1e300;
        paint::PaintStats stats{};
        for (int run = 0; run < repeat; run++) {
            const auto begin = std::chrono::steady_clock::now();
            paint::PaintStats sum{};
            for (int ty = 0; ty < tiles; ty++) {
                for (int tx = 0; tx < tiles; tx++) {
                    const int px0 = width * tx / tiles, px1 = width * (tx + 1) / tiles,
                              py0 = height * ty / tiles, py1 = height * (ty + 1) / tiles;
                    if (px1 <= px0 || py1 <= py0) {
                        continue;
                    }
                    paint::TileRequest request;
                    request.worldX = view[0] + px0 / scale;
                    request.worldY = view[1] + py0 / scale;
                    request.worldWidth = (px1 - px0) / scale;
                    request.worldHeight = (py1 - py0) / scale;
                    request.pixelsPerUnit = scale;
                    request.mode = paintMode;
                    request.mask = maskView;
                    if (withSurface) {
                        paint::paintSurface(prepared, request, context, tileSurface);
                        tile = {};
                    } else {
                        paint::paintTile(prepared, request, context, tile);
                    }
                    for (int y = 0; y < tile.height && py0 + y < height; y++) {
                        std::memcpy(
                            picture.data() + (static_cast<size_t>(py0 + y) * static_cast<size_t>(width) +
                                              static_cast<size_t>(px0)) *
                                                 4,
                            tile.rgba.data() + static_cast<size_t>(y) * static_cast<size_t>(tile.width) * 4,
                            static_cast<size_t>(std::min(tile.width, width - px0)) * 4);
                    }
                    const paint::PaintStats& s = context.stats;
                    sum.raster += s.raster, sum.relief += s.relief, sum.fields += s.fields,
                        sum.shadow += s.shadow, sum.ao += s.ao, sum.shade += s.shade, sum.total += s.total;
                }
            }
            const double ms =
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count();
            if (ms < best) {
                best = ms;
                stats = sum;
            }
        }
        if (background[0] >= 0) {
            for (size_t i = 0; i < picture.size(); i += 4) {
                const int a = picture[i + 3];
                for (size_t c = 0; c < 3; c++) {
                    picture[i + c] = static_cast<std::uint8_t>(
                        (picture[i + c] * a + background[c] * (255 - a) + 127) / 255);
                }
                picture[i + 3] = 255;
            }
        }
        SDL_Surface* surface =
            SDL_CreateSurfaceFrom(width, height, SDL_PIXELFORMAT_RGBA32, picture.data(), width * 4);
        if (!surface || !SDL_SavePNG(surface, outPath.c_str())) {
            throw std::runtime_error("cannot write " + outPath + ": " + SDL_GetError());
        }
        SDL_DestroySurface(surface);
        std::cout << outPath << ": " << width << " x " << height << " px, " << tiles * tiles
                  << " tile(s), prepare " << prepareMs << " ms, paint " << best << " ms ("
                  << best / (width * 1e-6 * height) << " ms per megapixel)\n"
                  << "  peeled rock: ";
        const paint::PeelStats peels = paint::peelStats(prepared);
        std::cout << peels.candidates[0] << " + " << peels.candidates[1] << " + " << peels.candidates[2]
                  << " candidates, " << peels.patches << " patches, " << peels.bytes / 1024 << " KiB, "
                  << peels.milliseconds << " ms\n"
                  << "  raster " << stats.raster << "  relief " << stats.relief << "  fields " << stats.fields
                  << "  shadow " << stats.shadow << "  ao " << stats.ao << "  shade " << stats.shade << '\n';
    } catch (const std::exception& error) {
        std::cerr << "terrain_paint_probe: " << error.what() << '\n';
        return 1;
    }
    return 0;
}
