// The batter (design B, with her bat) standing in a level, drawn by the renderer's model pass: by hand in a
// few poses and places, written as PNG pictures, and what the pass costs the GPU; and as the test
// engine.render.models.
//
//     model_probe <staged assets> <asset sources> <output folder> <level.json> [shot ...]
//     model_probe <staged assets> <asset sources> <output folder> <level.json> --overview
//     model_probe <staged assets> <asset sources> <output folder> <level.json> --measure [x]
//     model_probe <staged assets> <asset sources> <output folder> <level.json> --check|--write <golden>
//
// A shot is `name:x:pose[:facing[:lamp[:widthM[:depthM[:fromY]]]]]`: she stands on the first walk line at
// level x (metres) at or below the height fromY (the highest one by default), in a named pose
// (prkos::biped::namedPose; `none` leaves her out, to compare), facing right (r) or left (l), with or without
// a lamp (lamp) beside her, in a view widthM metres across centred on her, depthM metres behind the gameplay
// plane. --overview frames the whole level and lists its walk lines; --measure draws 300 frames of a
// 1920 x 1080 view, waiting for the GPU each time, with no model and with two batters, and prints the median
// and 95th percentile.
//
// --check tests that no tile of the rock is painted twice; that a level drawn with no model, before any is
// uploaded, after, and with one far out of view, is the same to the byte; that a model of more joints than
// the pass takes is refused; and that three pictures match the golden file within a tolerance: her standing
// at x = 10 in the level (on the rock in the sun, her shadow on it), at x = 46 on the floor of the hall cast
// there (levels/examples/set-in-rock.json), and in plain light with a lamp. The golden holds each as the mean
// colour of 20 x 20 pixel cells. --write rewrites it; look at the pictures it saves
// into the output folder before committing it.
//
// It needs an SDL GPU device (no window) and exits with 77 without one.
#include "prkos/character/bipedSkin.hpp"
#include "prkos/character/skins.hpp"
#include "prkos/level/builtGround.hpp"
#include "prkos/level/levelBuildings.hpp"
#include "prkos/level/levelDaylight.hpp"
#include "prkos/model/gltf.hpp"
#include "prkos/render/painterlyRenderer.hpp"
#include "prkos/render/terrainLayer.hpp"
#include "prkos/runtime/buildingScene.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <memory>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

using namespace prkos;

namespace {
void check(bool ok, const char* what) {
    if (!ok) {
        throw std::runtime_error(std::string(what) + ": " + SDL_GetError());
    }
}

std::vector<std::string> split(const std::string& text, char separator) {
    std::vector<std::string> parts;
    std::stringstream stream(text);
    for (std::string part; std::getline(stream, part, separator);) {
        parts.push_back(part);
    }
    return parts;
}

double number(const std::string& text) {
    double value = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (error != std::errc{} || end != text.data() + text.size()) {
        throw std::runtime_error("not a number: '" + text + "'");
    }
    return value;
}

/// A level as the game loads it, with its rock painted on the GPU device.
struct Level {
    LevelDocument document;
    std::shared_ptr<const LevelTerrain> terrain;
    std::optional<BuiltGround> ground;
    paint::BuildingScene buildings;
    std::shared_ptr<const geometry::Daylight> daylight;
    LevelDaylight daylightCache;

    explicit Level(const std::filesystem::path& file) : document(LevelDocument::load(file)) {
        if (document.terrain) {
            terrain = generateTerrain(*document.terrain, TerrainDetail::Full, nullptr, document.perspective,
                                      document.contentBounds());
        }
        ConstructionIslands islands;
        islands.update(document, terrain ? terrain->ground : GroundSurvey{});
        const auto built = castBuildings(document, terrain);
        ground.emplace(terrain ? terrain->ground : GroundSurvey{}, built);
        buildings = paint::prepareBuildingScene(document, built, terrain.get(), ground->walks);
        daylight = daylightCache.update(islands, terrain.get(), document.perspective);
    }
    /// What a frame draws of it, with the rock of `rock` as prepared.
    paint::Backdrop backdrop(const paint::TerrainLayer& rock) const {
        paint::Backdrop made;
        made.behind = rock.quads();
        made.daylight = daylight;
        buildings.show(made);
        return made;
    }
    /// The walkable ground at x: the first walk line at or below the height `fromY` there.
    std::optional<double> groundAt(double x, double fromY = -1e9) const {
        std::optional<double> best;
        const auto consider = [&](const Ring& line) {
            for (size_t i = 0; i + 1 < line.size(); ++i) {
                const auto a = line[i], b = line[i + 1];
                if (x >= a.x && x <= b.x && b.x > a.x) {
                    const double y = a.y + (b.y - a.y) * (x - a.x) / (b.x - a.x);
                    if (y >= fromY && (!best || y < *best)) {
                        best = y;
                    }
                }
            }
        };
        for (const auto& walk : ground->walks) {
            consider(walk.points);
        }
        return best;
    }
};

/// The batter and her bat, bound and uploaded.
struct Batter {
    biped::Body body{biped::defaultBodySpec()};
    std::shared_ptr<const model::Model> model;
    std::optional<character::BipedSkin> skin;
    model::Model bat;
    paint::ModelHandle herHandle, batHandle;

    Batter(paint::PainterlyRenderer& painter, const std::filesystem::path& sources) {
        const auto info = character::readSkinInfo(sources / "characters/batter/skins/design-b");
        model = std::make_shared<const model::Model>(model::loadGlb(info.modelFile()));
        skin.emplace(model, body,
                     character::BindingOptions{.jointOfBone = info.jointOfBone, .fitDirections = true});
        for (const auto& item : character::listSkins(sources / "items/bat/skins")) {
            if (item.id == "design-b") {
                bat = model::loadGlb(item.modelFile());
            }
        }
        check(!bat.vertices.empty(), "Find the design-b bat");
        const auto start = SDL_GetTicksNS();
        herHandle = painter.uploadModel(*model);
        batHandle = painter.uploadModel(bat);
        std::cout << "uploaded the batter (" << model->triangleCount() << " triangles, "
                  << model->joints.size() << " joints) and the bat in "
                  << double(SDL_GetTicksNS() - start) / 1e6 << " ms\n";
    }

    /// Her pose standing with her soles at (x, groundY) level metres, `depthM` behind the gameplay plane.
    struct Placed {
        character::SkinPose her, bat;
    };
    Placed stand(const std::string& pose, double x, double groundY, bool facingRight, double depthM) const {
        const double unitsPerMetre = body.unitsPerCm() * 100;
        biped::Pose p;
        p.joints = biped::namedPose(pose);
        p.yawDeg = facingRight ? 0 : 180;
        const biped::SolveOptions options{.cheat = biped::Cheat{8, 16, 24}};
        p = biped::grounded(body, p, x * unitsPerMetre, groundY * unitsPerMetre, options);
        p.root.z = depthM * unitsPerMetre;
        const biped::Solved solved = biped::solve(body, p, options);
        Placed placed;
        skin->pose(body, solved, placed.her);
        placed.bat = character::itemPose(solved.attachments[std::size_t(body.attachment("bat"))],
                                         solved.bones[biped::HandR].rotation, unitsPerMetre);
        return placed;
    }
    std::array<paint::ModelInstance, 2> instances(const Placed& placed) const {
        const auto instance = [](paint::ModelHandle handle, const character::SkinPose& pose) {
            return paint::ModelInstance{.model = handle,
                                        .origin = {pose.originM.x, pose.originM.y},
                                        .depthM = pose.originM.z,
                                        .palette = pose.palette};
        };
        return {instance(herHandle, placed.her), instance(batHandle, placed.bat)};
    }
};

/// Draws a level and models into an offscreen target and saves it.
struct Studio {
    SDL_GPUDevice* device;
    SDL_Renderer* renderer;
    int width, height;
    SDL_Texture* target{};

    Studio(SDL_GPUDevice* gpu, int w, int h) : device(gpu), width(w), height(h) {
        renderer = SDL_CreateGPURenderer(device, nullptr);
        check(renderer != nullptr, "Create the compositor");
        target = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET, w, h);
        check(target != nullptr && SDL_SetRenderTarget(renderer, target), "Create the target");
    }
    ~Studio() {
        SDL_DestroyTexture(target);
        SDL_DestroyRenderer(renderer);
    }
    Viewport viewport() const {
        return {width, height, width, height};
    }
    /// The picture drawn, RGBA, row by row.
    std::vector<std::uint8_t> pixels() const {
        SDL_Surface* read = SDL_RenderReadPixels(renderer, nullptr);
        check(read != nullptr, "Read the target back");
        SDL_Surface* rgba = SDL_ConvertSurface(read, SDL_PIXELFORMAT_RGBA32);
        SDL_DestroySurface(read);
        check(rgba != nullptr, "Convert the picture");
        std::vector<std::uint8_t> out(std::size_t(width) * std::size_t(height) * 4);
        for (int y = 0; y < height; ++y) {
            const auto* row =
                static_cast<const std::uint8_t*>(rgba->pixels) + std::ptrdiff_t(y) * rgba->pitch;
            std::copy_n(row, width * 4, out.begin() + std::ptrdiff_t(y) * width * 4);
        }
        SDL_DestroySurface(rgba);
        return out;
    }
    void save(const std::filesystem::path& file) const {
        SDL_Surface* read = SDL_RenderReadPixels(renderer, nullptr);
        check(read != nullptr, "Read the target back");
        check(SDL_SavePNG(read, file.string().c_str()), "Save the picture");
        SDL_DestroySurface(read);
        std::cout << "wrote " << file.string() << '\n';
    }
};

/// Draw until the rock is painted and the materials have loaded.
paint::RenderStats drawFinished(Studio& studio, paint::PainterlyRenderer& painter, paint::TerrainLayer& rock,
                                const Level& level, const Camera& camera, const paint::Appearance& look,
                                std::span<const paint::ModelInstance> models) {
    paint::RenderStats stats;
    for (int attempt = 0; attempt < 2000; ++attempt) {
        check(SDL_SetRenderDrawColor(studio.renderer, 18, 27, 33, 255) && SDL_RenderClear(studio.renderer),
              "Clear the target");
        rock.prepare(camera, studio.viewport());
        stats = painter.draw({}, camera, studio.viewport(), look, true, level.backdrop(rock), models);
        if (!stats.pending && rock.complete()) {
            break;
        }
        SDL_Delay(5);
    }
    return stats;
}

/// A picture as the mean colour of its cells of `cell` x `cell` pixels: a line of hex RGB per row of cells.
std::vector<std::string> cellsOf(const std::vector<std::uint8_t>& rgba, int width, int height, int cell) {
    std::vector<std::string> rows;
    for (int cy = 0; cy + cell <= height; cy += cell) {
        std::string line;
        for (int cx = 0; cx + cell <= width; cx += cell) {
            std::array<int, 3> sum{};
            for (int y = cy; y < cy + cell; ++y) {
                for (int x = cx; x < cx + cell; ++x) {
                    for (int c = 0; c < 3; ++c) {
                        sum[std::size_t(c)] +=
                            rgba[(std::size_t(y) * std::size_t(width) + std::size_t(x)) * 4 + std::size_t(c)];
                    }
                }
            }
            std::array<char, 8> hex{};
            std::snprintf(hex.data(), hex.size(), "%02x%02x%02x", sum[0] / (cell * cell),
                          sum[1] / (cell * cell), sum[2] / (cell * cell));
            line += (line.empty() ? "" : " ") + std::string(hex.data());
        }
        rows.push_back(line);
    }
    return rows;
}

/// How far `seen` is from `expected` (rows of cells as cellsOf writes them): the cells whose colour is off by
/// more than 12 of 255 in a channel, and the most any is off. Empty if they match.
std::string differences(const std::vector<std::string>& expected, const std::vector<std::string>& seen) {
    if (expected.size() != seen.size()) {
        return "the golden has " + std::to_string(expected.size()) + " rows, the picture " +
               std::to_string(seen.size());
    }
    int off = 0, worst = 0, cells = 0;
    for (std::size_t row = 0; row < seen.size(); ++row) {
        if (expected[row].size() != seen[row].size()) {
            return "row " + std::to_string(row) + " has another number of cells";
        }
        for (std::size_t at = 0; at + 6 <= seen[row].size(); at += 7, ++cells) {
            int most = 0;
            for (std::size_t c = 0; c < 6; c += 2) {
                const int a = std::stoi(expected[row].substr(at + c, 2), nullptr, 16);
                const int b = std::stoi(seen[row].substr(at + c, 2), nullptr, 16);
                most = std::max(most, std::abs(a - b));
            }
            off += most > 12 ? 1 : 0;
            worst = std::max(worst, most);
        }
    }
    // A driver may round a little differently along an edge; a cell off by more than 48, or more than one in
    // a hundred off at all, is a different picture.
    if (worst > 48 || off * 100 > cells) {
        return std::to_string(off) + " of " + std::to_string(cells) + " cells differ, by up to " +
               std::to_string(worst);
    }
    return {};
}

/// --check and --write (see the top of the file).
int checkPictures(Studio& studio, paint::PainterlyRenderer& painter, paint::TerrainLayer& rock,
                  const Level& level, const paint::Appearance& look, const std::filesystem::path& sources,
                  const std::filesystem::path& output, const std::filesystem::path& golden, bool write) {
    const double x = 10;
    const double ground = *level.groundAt(x);
    const Camera camera{{x, ground - .9}, 16 / 6.};
    const auto drawn = [&](std::span<const paint::ModelInstance> models) {
        drawFinished(studio, painter, rock, level, camera, look, models);
        return studio.pixels();
    };

    int failures = 0;
    // Each tile of the rock is painted and uploaded once: while it waits for its upload it is not asked for
    // again.
    {
        const auto first = rock.prepare(camera, studio.viewport());
        size_t uploaded = first.textures;
        paint::TerrainLayerStats tiles = first;
        for (int frame = 0; frame < 100 && uploaded == tiles.textures; ++frame) {
            SDL_Delay(5);
            tiles = rock.prepare(camera, studio.viewport());
            uploaded += tiles.uploaded;
        }
        if (uploaded != tiles.textures) {
            std::cout << "FAIL: " << uploaded << " uploads for " << tiles.textures << " tiles of rock\n";
            ++failures;
        }
    }

    // No model leaves the picture as it was: before any is uploaded, after, and with one out of view.
    const auto before = drawn({});
    Batter batter(painter, sources);
    const auto away = batter.stand("stand", x + 200, ground, true, 0); // the instances point into it
    const auto far = batter.instances(away);
    const auto same = [&](const char* what, const std::vector<std::uint8_t>& after) {
        if (after != before) {
            std::size_t differing = 0;
            for (std::size_t i = 0; i < after.size(); i += 4) {
                differing +=
                    std::equal(after.begin() + std::ptrdiff_t(i), after.begin() + std::ptrdiff_t(i + 4),
                               before.begin() + std::ptrdiff_t(i))
                        ? 0
                        : 1;
            }
            std::cout << "FAIL: the level " << what << " differs from the level before any model in "
                      << differing << " pixels\n";
            studio.save(output / "model-differs.png");
            ++failures;
        }
    };
    same("with no model", drawn({}));
    same("with a model far out of view", drawn(far));

    // A model of more joints than a palette holds is refused.
    model::Model many = batter.bat;
    many.joints.resize(paint::maxModelJoints + 1, many.joints.front());
    try {
        painter.releaseModel(painter.uploadModel(many));
        std::cout << "FAIL: a model of " << many.joints.size() << " joints was taken\n";
        ++failures;
    } catch (const std::runtime_error& refused) {
        if (std::string(refused.what()).find(std::to_string(paint::maxModelJoints)) == std::string::npos) {
            std::cout << "FAIL: refused without saying how many joints it takes: " << refused.what() << '\n';
            ++failures;
        }
    }

    // Her in the level, and in plain light with a cool lamp in front of her.
    std::vector<std::pair<std::string, std::vector<std::string>>> pictures;
    const auto keep = [&](const std::string& name) {
        studio.save(output / ("model-" + name + ".png"));
        pictures.emplace_back(name, cellsOf(studio.pixels(), studio.width, studio.height, 20));
    };
    const auto standing = batter.stand("stand", x, ground, true, 0);
    drawn(batter.instances(standing));
    keep("level");
    const double hallX = 46, hallFloor = *level.groundAt(hallX, 15);
    drawFinished(studio, painter, rock, level, Camera{{hallX, hallFloor - .9}, camera.zoom}, look,
                 batter.instances(batter.stand("stand", hallX, hallFloor, true, 0)));
    keep("hall");
    const auto raised = batter.stand("raiseRight", 0, 0, false, 0);
    const std::array<paint::Lamp, 1> lamp{
        {{.position = {-.6, -1.2}, .reachM = 3, .strength = 1.2f, .colour = {.4f, .6f, 1}}}};
    check(SDL_SetRenderDrawColor(studio.renderer, 18, 27, 33, 255) && SDL_RenderClear(studio.renderer),
          "Clear the target");
    painter.drawModels(batter.instances(raised), Camera{{0, -.9}, 4}, studio.viewport(),
                       paint::PlainLight{.lamps = lamp}, true);
    keep("plain");
    painter.releaseModel(batter.herHandle);
    painter.releaseModel(batter.batHandle);

    if (write) {
        std::ofstream file(golden);
        file << "# engine.render.models: the mean colour of 20 x 20 pixel cells (model_probe --check; "
                "rewrite it"
                " with --write and look at the pictures)\n";
        for (const auto& [name, rows] : pictures) {
            file << "picture " << name << '\n';
            for (const auto& row : rows) {
                file << row << '\n';
            }
        }
        check(file.good(), "Write the golden file");
        std::cout << "wrote " << golden.string() << '\n';
        return failures == 0 ? 0 : 1;
    }
    std::ifstream file(golden);
    if (!file) {
        throw std::runtime_error("no golden file " + golden.string());
    }
    std::vector<std::pair<std::string, std::vector<std::string>>> expected;
    for (std::string line; std::getline(file, line);) {
        if (line.empty() || line.front() == '#') {
            continue;
        }
        if (line.starts_with("picture ")) {
            expected.emplace_back(line.substr(8), std::vector<std::string>{});
        } else if (!expected.empty()) {
            expected.back().second.push_back(line);
        }
    }
    for (const auto& [name, rows] : pictures) {
        const auto found = std::ranges::find_if(expected, [&](const auto& e) { return e.first == name; });
        const std::string problem =
            found == expected.end() ? "not in the golden file" : differences(found->second, rows);
        if (!problem.empty()) {
            std::cout << "FAIL: the picture " << name << ": " << problem << '\n';
            ++failures;
        }
    }
    std::cout << (failures == 0 ? "ok" : "failed") << '\n';
    return failures == 0 ? 0 : 1;
}

int run(int argc, char** argv) {
    const std::filesystem::path staged = argv[1], sources = argv[2], output = argv[3];
    std::filesystem::create_directories(output);
    SDL_GPUDevice* device = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_SPIRV, false, nullptr);
    if (!device) {
        std::cout << "skipped: no SDL GPU device (" << SDL_GetError() << ")\n";
        return 77;
    }
    const std::unique_ptr<SDL_GPUDevice, decltype(&SDL_DestroyGPUDevice)> owner(device, SDL_DestroyGPUDevice);
    {
        const std::string mode = argc > 5 ? argv[5] : "";
        Studio studio(device, mode == "--measure" ? 1920 : 1280, mode == "--measure" ? 1080 : 800);
        const Level level(argv[4]);
        paint::PainterlyRenderer painter(device, studio.renderer, staged);
        paint::TerrainLayer rock(device, staged);
        if (level.terrain) {
            rock.show({level.terrain, &level.terrain->scene},
                      {.origin = {level.terrain->extent.left, level.terrain->extent.top},
                       .unitsPerMetre = terrainUnitsPerMetre,
                       .frontZ = level.terrain->frontZ},
                      level.buildings.contact);
        }
        paint::Appearance look;
        look.perspective = level.document.perspective;
        const std::string stem = std::filesystem::path(argv[4]).stem().string();
        if (mode == "--check" || mode == "--write") {
            if (argc < 7) {
                throw std::runtime_error(mode + " needs the golden file");
            }
            return checkPictures(studio, painter, rock, level, look, sources, output, argv[6],
                                 mode == "--write");
        }
        Batter batter(painter, sources);

        if (mode == "--overview") {
            const auto& e = level.terrain->extent;
            const Camera camera{{(e.left + e.right) / 2, (e.top + e.bottom) / 2},
                                std::min(16 / (e.right - e.left), 10 / (e.bottom - e.top))};
            drawFinished(studio, painter, rock, level, camera, look, {});
            studio.save(output / (stem + "-overview.png"));
            for (const auto& walk : level.ground->walks) {
                std::cout << "walk";
                for (const auto p : walk.points) {
                    std::cout << " (" << p.x << ", " << p.y << ")";
                }
                std::cout << '\n';
            }
            return 0;
        }
        if (mode == "--measure") {
            const double x = number(argc > 6 ? argv[6] : "0");
            const double y = *level.groundAt(x);
            const Camera camera{{x, y - 1.5}, 1}; // 16 m across, as the game shows
            const auto first = batter.stand("stand", x - 1, y, true, 0);
            const auto second = batter.stand("stride", x + 1, *level.groundAt(x + 1), false, .3);
            const auto a = batter.instances(first), b = batter.instances(second);
            const std::array<paint::ModelInstance, 4> two{a[0], a[1], b[0], b[1]};
            for (const bool models : {false, true, false, true}) {
                const std::span<const paint::ModelInstance> drawn =
                    models ? std::span<const paint::ModelInstance>(two)
                           : std::span<const paint::ModelInstance>{};
                drawFinished(studio, painter, rock, level, camera, look, drawn);
                std::vector<double> gpu, cpu;
                for (int frame = 0; frame < 300; ++frame) {
                    check(SDL_RenderClear(studio.renderer), "Clear the target");
                    rock.prepare(camera, studio.viewport());
                    const auto stats =
                        painter.draw({}, camera, studio.viewport(), look, true, level.backdrop(rock), drawn);
                    gpu.push_back(stats.fenceMs + stats.submitMs);
                    cpu.push_back(stats.encodeMs);
                    SDL_RenderPresent(studio.renderer);
                }
                const auto report = [](const char* what, std::vector<double> v) {
                    std::ranges::sort(v);
                    std::cout << ' ' << what << " median " << v[v.size() / 2] << " p95 "
                              << v[v.size() * 95 / 100] << " max " << v.back() << " ms;";
                };
                std::cout << (models ? "two batters:" : "no model:   ");
                report("encode", cpu);
                report("GPU wait", gpu);
                std::cout << '\n';
            }
            return 0;
        }
        for (int i = 5; i < argc; ++i) {
            const auto fields = split(argv[i], ':');
            if (fields.size() < 3) {
                throw std::runtime_error(std::string("a shot is name:x:pose[:...], got ") + argv[i]);
            }
            const auto field = [&](size_t k, const char* otherwise) {
                return k < fields.size() && !fields[k].empty() ? fields[k] : std::string(otherwise);
            };
            const double x = number(fields[1]);
            const auto ground = level.groundAt(x, number(field(7, "-1e9")));
            if (!ground) {
                throw std::runtime_error("no walkable ground at x = " + fields[1]);
            }
            const double widthM = number(field(5, "6")), depthM = number(field(6, "0"));
            // The pose `none` draws the place without her, to compare.
            const auto placed = batter.stand(fields[2] == "none" ? "stand" : fields[2], x, *ground,
                                             field(3, "r") == "r", depthM);
            const auto both = batter.instances(placed);
            const auto instances = fields[2] == "none" ? std::span<const paint::ModelInstance>{}
                                                       : std::span<const paint::ModelInstance>(both);
            paint::Appearance shot = look;
            if (field(4, "") == "lamp") {
                shot.lamps = {{.position = {x + .9, *ground - 1.6},
                               .reachM = 4,
                               .strength = 1.6f,
                               .colour = {1, .62f, .3f}}};
            }
            Camera camera{{x, *ground - .9}, 16 / widthM};
            const auto stats = drawFinished(studio, painter, rock, level, camera, shot, instances);
            std::cout << fields[0] << ": at (" << x << ", " << *ground << "), " << stats.models << " models, "
                      << stats.draws << " draws\n";
            studio.save(output / (stem + "-" + fields[0] + ".png"));
        }
        painter.releaseModel(batter.herHandle);
        painter.releaseModel(batter.batHandle);
    }
    return 0;
}
} // namespace

int main(int argc, char** argv) {
    if (argc < 5) {
        std::cerr
            << "usage: model_probe <staged assets> <asset sources> <output folder> <level.json> [shot ...]"
               " | --overview | --measure [x]\n";
        return 2;
    }
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        std::cout << "skipped: no video (" << SDL_GetError() << ")\n";
        return 77;
    }
    int status = 1;
    try {
        status = run(argc, argv);
    } catch (const std::exception& error) {
        std::cerr << "model_probe: " << error.what() << '\n';
    }
    SDL_Quit();
    return status;
}
