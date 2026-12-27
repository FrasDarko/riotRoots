// The generated figures (prkos/procgen/figures) as the game draws them: the prototype skins on disk - the
// batter, her bat, the Crawler - made by their generators, posed by the engine's motion and drawn by the
// renderer's model pass in plain light, written as PNG pictures to compare with the animation prototype's
// drawings.
//
//     figures_probe <staged assets> <asset sources> <output folder> [skin id ...]
//
// With skin ids (folders of assets/characters/batter/skins) it draws those skins, each beside design-b, in
// her poses (stand, a gait frame, her swing, crouched, her bind pose from the side, the front and the back,
// and her hands close) holding the bat of the skin's descriptor, as <output folder>/skinb-<id>-<view>.png,
// and nothing else.
//
// It writes figures-batter-apose.png (her bind pose: facing right, the viewer, away), figures-batter-walk.png
// (frames of her walk, one turned toward the viewer), figures-batter-bat.png (standing with the bat, raised,
// in her swing, crouched), figures-batter-close.png (her head and hands, close), figures-crawler.png (the
// Crawler in its neutral stance and after a second's walk), figures-crawler-close.png and
// figures-crawler-turning.png (half way round: both eyes half covered), and fails when a picture shows
// nothing of them. It needs an SDL GPU device (no window) and exits with 77 without one.
#include "figurePoses.hpp"

#include "prkos/character/bipedSkin.hpp"
#include "prkos/character/crawlerSkin.hpp"
#include "prkos/character/skinModel.hpp"
#include "prkos/render/painterlyRenderer.hpp"

#include <SDL3/SDL.h>

#include <array>
#include <cstdio>
#include <iostream>
#include <memory>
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

/// An offscreen picture the models are drawn into.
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
    /// Save the picture; return the share of its pixels that are not the background.
    double save(const std::filesystem::path& file) const {
        SDL_Surface* read = SDL_RenderReadPixels(renderer, nullptr);
        check(read != nullptr, "Read the target back");
        check(SDL_SavePNG(read, file.string().c_str()), "Save the picture");
        SDL_Surface* rgba = SDL_ConvertSurface(read, SDL_PIXELFORMAT_RGBA32);
        SDL_DestroySurface(read);
        check(rgba != nullptr, "Convert the picture");
        long covered = 0;
        for (int y = 0; y < height; ++y) {
            const auto* row =
                static_cast<const std::uint8_t*>(rgba->pixels) + std::ptrdiff_t(y) * rgba->pitch;
            for (int x = 0; x < width; ++x) {
                covered += row[4 * x] != 18 || row[4 * x + 1] != 27 || row[4 * x + 2] != 33 ? 1 : 0;
            }
        }
        SDL_DestroySurface(rgba);
        std::cout << "wrote " << file.string() << '\n';
        return double(covered) / (double(width) * height);
    }
};

paint::ModelInstance instance(paint::ModelHandle handle, const character::SkinPose& pose) {
    return {.model = handle,
            .origin = {pose.originM.x, pose.originM.y},
            .depthM = pose.originM.z,
            .palette = pose.palette};
}

/// The batter's skins side by side: `design-b` on the left, `id` on the right, in a few poses.
int compareSkins(Studio& studio, paint::PainterlyRenderer& painter, const std::filesystem::path& sources,
                 const std::filesystem::path& output, const std::string& id) {
    const biped::Body body(biped::defaultBodySpec());
    const biped::Body emptyHanded(biped::release(body.spec(), biped::Side::Right));
    const double u = body.unitsPerCm() * 100;
    struct Wearer {
        std::shared_ptr<const model::Model> model;
        std::unique_ptr<character::BipedSkin> skin;
        model::Model bat;
        paint::ModelHandle modelHandle{}, batHandle{};
    };
    std::vector<Wearer> wearers;
    for (const std::string& skinId : {std::string("design-b"), id}) {
        const auto info = character::readSkinInfo(sources / "characters/batter/skins" / skinId);
        Wearer w;
        w.model = std::make_shared<const model::Model>(character::skinModel(info, {.body = &body}));
        w.skin = std::make_unique<character::BipedSkin>(
            w.model, body, character::BindingOptions{.jointOfBone = info.jointOfBone});
        const auto itemSkin = info.items.find("bat");
        w.bat = character::skinModel(
            character::readSkinInfo(sources / "items/bat/skins" /
                                    (itemSkin == info.items.end() ? "design-b" : itemSkin->second)),
            {.body = &body});
        w.modelHandle = painter.uploadModel(*w.model, w.skin->shadowJoints());
        w.batHandle = painter.uploadModel(w.bat);
        std::cout << skinId << ": " << w.model->triangleCount() << " triangles, " << w.model->joints.size()
                  << " joints, " << w.model->images.size() << " images\n";
        wearers.push_back(std::move(w));
    }
    int failures = 0;
    std::vector<character::SkinPose> placed;
    placed.reserve(16);
    // One picture: each wearer in its place, in the solved pose made for it by `make(x)`.
    const auto picture = [&](const char* view, const Camera& camera, double separation, bool withBat,
                             const auto& make) {
        std::vector<paint::ModelInstance> shown;
        placed.clear();
        for (std::size_t i = 0; i < wearers.size(); ++i) {
            const biped::Body& who = withBat ? body : emptyHanded;
            const double x = (i == 0 ? -0.5 : 0.5) * separation * u;
            const biped::Solved solved = make(who, x);
            placed.emplace_back();
            wearers[i].skin->pose(who, solved, placed.back());
            shown.push_back(instance(wearers[i].modelHandle, placed.back()));
            if (withBat) {
                placed.push_back(
                    character::itemPose(solved.attachments[static_cast<std::size_t>(who.attachment("bat"))],
                                        solved.bones[biped::HandR].rotation, u));
                shown.push_back(instance(wearers[i].batHandle, placed.back()));
            }
        }
        check(SDL_SetRenderDrawColor(studio.renderer, 18, 27, 33, 255) && SDL_RenderClear(studio.renderer),
              "Clear the target");
        painter.drawModels(shown, camera, studio.viewport(), paint::PlainLight{}, true);
        if (studio.save(output / ("skinb-" + id + "-" + view + ".png")) < 0.01) {
            ++failures;
        }
    };
    const Camera whole{{0, -0.95}, 16 / 3.6};
    const auto standingAt = [&](const char* name, double yaw) {
        return [=](const biped::Body& who, double x) { return figurePoses::standing(who, name, x, yaw); };
    };
    picture("stand", whole, 1.6, true, standingAt("stand", 0));
    picture("gait", whole, 1.6, true, [&](const biped::Body& who, double x) {
        return figurePoses::walking(who, 0.9, 35, x - 0.6 * u);
    });
    picture("swing", whole, 1.6, true,
            [&](const biped::Body& who, double x) { return figurePoses::swinging(who, 0.38, x); });
    picture("crouch", whole, 1.6, true,
            [&](const biped::Body& who, double x) { return figurePoses::crouched(who, x); });
    picture("front", whole, 1.2, true, standingAt("stand", -90));
    picture("back", whole, 1.2, true, standingAt("stand", 90));
    picture("apose", whole, 1.2, false,
            [&](const biped::Body& who, double x) { return figurePoses::aPose(who, x); });
    picture("hands", Camera{{0.2, -0.9}, 16 / 1.5}, 1.2, true, standingAt("stand", 20));
    picture("head", Camera{{0, -1.55}, 16 / 0.9}, 0.5, true, standingAt("stand", 70));
    for (Wearer& w : wearers) {
        painter.releaseModel(w.modelHandle);
        painter.releaseModel(w.batHandle);
    }
    std::cout << (failures == 0 ? "ok" : "failed") << '\n';
    return failures == 0 ? 0 : 1;
}

// With an orthographic camera a depth of walkFrontM / rise would be infinite.
// The bright eyes are then overwritten by the visor, which is submitted later.
void checkOrthographic(Studio& studio, paint::PainterlyRenderer& painter,
                       const std::filesystem::path& sources, const std::filesystem::path& output) {
    const biped::Body body(biped::release(biped::defaultBodySpec(), biped::Side::Right));
    const auto info = character::readSkinInfo(sources / "characters/batter/skins/model-d");
    const auto model = std::make_shared<const model::Model>(character::skinModel(info, {.body = &body}));
    const character::BipedSkin skin(model, body);
    const auto handle = painter.uploadModel(*model, skin.shadowJoints());
    std::array<character::SkinPose, 3> placed;
    std::array<paint::ModelInstance, 3> shown;
    const biped::SolveOptions plain{.cheat = {}, .rhythm = false, .limits = false};
    constexpr std::array<double, 3> yaw{-90, -180, 90};
    for (std::size_t i = 0; i < yaw.size(); ++i) {
        biped::Pose pose;
        pose.joints[biped::UpperarmR] = pose.joints[biped::UpperarmL] = {0, 15, 0};
        pose.yawDeg = yaw[i];
        const double x = (double(i) - 1) * body.unitsPerCm() * 110;
        const auto solved = biped::solve(body, biped::grounded(body, pose, x, 0, plain), plain);
        skin.pose(body, solved, placed[i]);
        shown[i] = instance(handle, placed[i]);
    }
    check(SDL_SetRenderDrawColor(studio.renderer, 18, 27, 33, 255) && SDL_RenderClear(studio.renderer),
          "Clear the target");
    const auto stats = painter.drawModels(shown, {{0, -.96}, 16 / 3.4}, studio.viewport(), {.rise = 0}, true);
    check(stats.draws == shown.size() * model->parts.size(), "One draw per material");
    studio.save(output / "figures-model-d.png");
    SDL_Surface* read = SDL_RenderReadPixels(studio.renderer, nullptr);
    check(read != nullptr, "Read orthographic preview");
    int eyes = 0;
    for (int y = 0; y < studio.height / 3; ++y) {
        for (int x = 0; x < studio.width / 3; ++x) {
            Uint8 r, g, b, a;
            if (SDL_ReadSurfacePixel(read, x, y, &r, &g, &b, &a) && r > 220 && g > 210 && b > 110) {
                ++eyes;
            }
        }
    }
    SDL_DestroySurface(read);
    painter.releaseModel(handle);
    check(eyes > 20, "The eyes must be visible in front of the visor");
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
    int failures = 0;
    {
        Studio studio(device, 1280, 800);
        paint::PainterlyRenderer painter(device, studio.renderer, staged);
        if (argc > 4) {
            return compareSkins(studio, painter, sources, output, argv[4]);
        }

        checkOrthographic(studio, painter, sources, output);

        // The skins as the game finds them: folders that name their generators.
        const biped::Body body(biped::defaultBodySpec());
        const biped::Body emptyHanded(biped::release(body.spec(), biped::Side::Right));
        const crawler::Rig rig = crawler::build({});
        const auto batterInfo = character::readSkinInfo(sources / "characters/batter/skins/prototype");
        const auto batInfo = character::readSkinInfo(sources / "items/bat/skins/prototype");
        const auto crawlerInfo = character::readSkinInfo(sources / "characters/crawler/skins/prototype");
        const auto batter =
            std::make_shared<const model::Model>(character::skinModel(batterInfo, {.body = &body}));
        const model::Model bat = character::skinModel(batInfo, {.body = &body});
        const auto machine =
            std::make_shared<const model::Model>(character::skinModel(crawlerInfo, {.crawler = &rig}));
        const character::BipedSkin her(batter, body, {.jointOfBone = batterInfo.jointOfBone});
        const character::CrawlerSkin it(machine, rig);
        const paint::ModelHandle herHandle = painter.uploadModel(*batter, her.shadowJoints());
        const paint::ModelHandle batHandle = painter.uploadModel(bat);
        const paint::ModelHandle itsHandle = painter.uploadModel(*machine, it.shadowJoints());
        std::cout << "the batter: " << batter->triangleCount() << " triangles, " << batter->joints.size()
                  << " joints; the bat: " << bat.triangleCount()
                  << "; the Crawler: " << machine->triangleCount() << " triangles, " << machine->joints.size()
                  << " joints\n";

        const double unitsPerMetre = body.unitsPerCm() * 100;
        std::vector<character::SkinPose> placed; // the instances point into it
        placed.reserve(16);
        std::vector<paint::ModelInstance> shown;
        const auto pose = [&](const biped::Body& who, const biped::Solved& solved, bool withBat) {
            placed.emplace_back();
            her.pose(who, solved, placed.back());
            shown.push_back(instance(herHandle, placed.back()));
            if (withBat) {
                placed.push_back(
                    character::itemPose(solved.attachments[static_cast<std::size_t>(who.attachment("bat"))],
                                        solved.bones[biped::HandR].rotation, unitsPerMetre));
                shown.push_back(instance(batHandle, placed.back()));
            }
        };
        const auto picture = [&](const char* name, const Camera& camera) {
            check(SDL_SetRenderDrawColor(studio.renderer, 18, 27, 33, 255) &&
                      SDL_RenderClear(studio.renderer),
                  "Clear the target");
            const paint::RenderStats stats =
                painter.drawModels(shown, camera, studio.viewport(), paint::PlainLight{}, true);
            const double covered = studio.save(output / (std::string("figures-") + name + ".png"));
            std::cout << "  " << name << ": " << stats.models << " models, " << stats.draws << " draws, "
                      << covered * 100 << " % covered\n";
            if (covered < 0.01) {
                std::cout << "FAIL: " << name << " shows nothing of them\n";
                ++failures;
            }
            shown.clear();
            placed.clear();
        };
        const double u = unitsPerMetre;

        const auto checkShadow = [&](std::size_t limit) {
            std::vector<aether::ObstacleShape> shapes;
            painter.opticalCasters(shown, {-10, 10, -10, 10}, Perspective{}.rise, shapes);
            check(!shapes.empty() && shapes.size() <= limit, "Fit only the main shadow capsules");
        };
        pose(emptyHanded, figurePoses::aPose(emptyHanded, -1.3 * u), false);
        checkShadow(15); // head, chest, pelvis and three segments per limb
        {
            biped::Pose turned;
            turned.joints[biped::UpperarmR] = turned.joints[biped::UpperarmL] = {0, 45, 0};
            turned.curl = {0.0, 0.0};
            const biped::SolveOptions plain{.cheat = {}, .rhythm = false, .limits = false};
            for (const auto& [x, yaw] : {std::pair{0.0, -90.0}, std::pair{1.3, 90.0}}) {
                turned.yawDeg = yaw;
                pose(emptyHanded,
                     biped::solve(emptyHanded, biped::grounded(emptyHanded, turned, x * u, 0, plain), plain),
                     false);
            }
        }
        picture("batter-apose", Camera{{0, -0.95}, 16 / 4.2});

        pose(body, figurePoses::walking(body, 0.9, 35, -2.86 * u), true);
        pose(body, figurePoses::walking(body, 1.15, 35, -2.01 * u), true);
        pose(body, figurePoses::walking(body, 0.6, 140, -2.56 * u), true);
        {
            biped::Pose turned;
            turned.joints = biped::namedPose("stride");
            turned.yawDeg = -50;
            pose(body,
                 biped::solve(body, biped::grounded(body, turned, 1.9 * u, 0, figurePoses::options),
                              figurePoses::options),
                 true);
        }
        picture("batter-walk", Camera{{0.2, -0.95}, 16 / 4.6});

        pose(body, figurePoses::standing(body, "stand", -1.6 * u), true);
        pose(body, figurePoses::standing(body, "raiseRight", -0.5 * u), true);
        pose(body, figurePoses::swinging(body, 0.38, 0.6 * u), true);
        pose(body, figurePoses::crouched(body, 1.7 * u), true);
        picture("batter-bat", Camera{{0, -0.95}, 16 / 4.8});

        pose(emptyHanded, figurePoses::standing(emptyHanded, "stand", 0, -60), false);
        pose(body, figurePoses::standing(body, "stand", 0.6 * u, -20), true);
        picture("batter-close", Camera{{0.35, -1.2}, 16 / 2.0});

        const auto crawl = [&](const crawler::Pose& p) {
            placed.emplace_back();
            it.pose(p, placed.back());
            shown.push_back(instance(itsHandle, placed.back()));
        };
        // (the neutral stance moved onto the floor, 1.6 m to the left)
        crawler::Pose rest = crawler::neutralPose(rig);
        const math::Vec3 by{-40, -rig.rideHeightCm * 0.25, 0};
        rest.position = rest.position + by;
        rest.seat = rest.seat + by;
        for (crawler::LegPose& leg : rest.legs) {
            for (math::Vec3* p : {&leg.hip, &leg.base, &leg.knee, &leg.ankle, &leg.foot}) {
                *p = *p + by;
            }
        }
        crawl(rest);
        checkShadow(1 + 4 * crawler::legCount);
        crawl(figurePoses::crawled(rig, 1.0, 0, Perspective{}.rise));
        picture("crawler", Camera{{0, -0.55}, 16 / 5.6});
        crawl(figurePoses::crawled(rig, 0.6, 0, Perspective{}.rise));
        picture("crawler-close", Camera{{0.45, -0.5}, 16 / 2.6});
        crawler::Pose turning = figurePoses::crawled(rig, 0.6, 0, Perspective{}.rise);
        turning.facingDeg = -90; // half way round: both eyes half lit
        turning.timeSeconds = 0;
        crawl(turning);
        picture("crawler-turning", Camera{{0.45, -0.5}, 16 / 2.6});

        painter.releaseModel(herHandle);
        painter.releaseModel(batHandle);
        painter.releaseModel(itsHandle);
    }
    std::cout << (failures == 0 ? "ok" : "failed") << '\n';
    return failures == 0 ? 0 : 1;
}
} // namespace

int main(int argc, char** argv) {
    if (argc < 4) {
        std::cerr << "usage: figures_probe <staged assets> <asset sources> <output folder>\n";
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
        std::cerr << "figures_probe: " << error.what() << '\n';
    }
    SDL_Quit();
    return status;
}
