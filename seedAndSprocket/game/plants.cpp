#include "game/plants.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <utility>

namespace seedAndSprocket {
using prkos::platform::checkSdl;

std::future<prkos::paint::VegetationScene> Plants::prepare(const Options& request) const {
    auto planting = world.vegetation();
    if (!planting.inGame || !world.terrain() || planting.density <= 0 ||
        (!planting.grass && !planting.flowers && !planting.moss && planting.patches.empty()))
        return {};
    return std::async(std::launch::async, [this, planting = std::move(planting), request,
                                           assets = prkos::platform::assetRoot(),
                                           file = levelToLoad(request)]() mutable {
        namespace g = prkos::grass;
        for (auto& bed : planting.patches) {
            if (!request.grassTest.empty() && request.grassTest != "walk")
                bed.flowers = false;
            if (request.meadowStyle == "legacy")
                continue;
            std::string name = request.meadowStyle == "off" ? "bujna" : request.meadowStyle;
            bool study = bed.id.starts_with("study-");
            if (study)
                name = bed.id == "study-0" ? "pitoma" : bed.id == "study-2" ? "divlja" : "bujna";
            if (bed.id == "finish")
                name = "pitoma";
            bed.style = name + ".grass.json";
            bed.flowers = false;
            if (bed.id == "first" || bed.id == "slope" || bed.id == "finish") {
                bed.strokes.clear();
                bed.region.reset();
            } else if (!bed.region) {
                // Keep deliberate holes, joins and narrow channels exactly as authored.
                auto style = g::preset(name == "pitoma" ? 0 : name == "divlja" ? 2 : 1);
                bed.region = style.profile->defaults;
                bed.region->threshold = 256;
                if (bed.id == "dense" || bed.id == "hundred") {
                    bed.region->tall = 1;
                    bed.region->visibility = 0;
                }
                if (bed.id == "west" || bed.id == "east")
                    bed.region->landings = {0, bed.right - bed.left};
            }
        }
        auto made = prkos::paint::prepareVegetation(std::move(planting), world.terrain()->brief.seed,
                                                    world.ground(), assets, file);
        if (request.meadowLayers != "111111" || request.meadowSingle) {
            for (auto& obj : made.patches) {
                auto& p = obj.patch;
                if (!p.style.profile)
                    continue;
                p.oneRow = request.meadowSingle;
                for (size_t i = 0; i < 6; ++i)
                    p.style.profile->enabled[i] &= request.meadowLayers[i] == '1';
                p.mesh();
            }
        }
        // The level document owns the editable history. Only the two live editing
        // demonstrations need a second copy after the mask and mesh are ready.
        for (auto& obj : made.patches) {
            auto& bed = obj.patch.bed;
            if (obj.patch.style.profile &&
                (!request.grassLab || request.fullGrass || (bed.id != "bridge" && bed.id != "dense")))
                decltype(bed.strokes){}.swap(bed.strokes);
        }
        return made;
    });
}

void Plants::begin(const Options& request) {
    begunNs = SDL_GetTicksNS();
    preparing = prepare(request);
}

void Plants::finish(const std::function<void()>& meanwhile) {
    if (!preparing.valid()) {
        return;
    }
    while (preparing.wait_for(std::chrono::milliseconds(16)) != std::future_status::ready) {
        meanwhile();
    }
    auto assets = prkos::platform::assetRoot();
    scene.emplace(preparing.get());
    renderer =
        std::make_unique<prkos::paint::VegetationRenderer>(graphics.gpu(), graphics.renderer(), assets);
    setMode();
    logSizes();
    renderer->upload(*scene, true);
    // Optional refinements and future brush edits reuse the resident texture.
    for (auto& obj : scene->patches)
        if (obj.patch.style.profile)
            obj.atlas.reset();
    for (auto& object : scene->patches) {
        auto& patch = object.patch;
        SDL_Log("Grass %s: %zu pages, %.2f%% bare, hash %llu", patch.bed.id.c_str(), patch.mask.pages.size(),
                100 * patch.bare(0, patch.surface.line.back().arc),
                static_cast<unsigned long long>(patch.mask.hash()));
    }
    SDL_Log("Vegetation ready: %zu cells, %zu source blades, %zu flowers", scene->field.cells.size(),
            scene->field.sourceCount, scene->field.flowerCount);
}

void Plants::setMode() {
    auto& grass = scene->grass;
    auto& mode = options.grassMode;
    grass.forced = options.grassLod;
    grass.depth = mode == "depth";
    grass.overdraw = mode == "overdraw";
    grass.receive = options.meadowShadow != "off";
    grass.vertexShadow = options.meadowShadow == "vertex";
    grass.interaction = options.meadowContact;
    grass.wind = options.meadowWind;
    if (mode == "wire") {
        grass.wire = true;
    }
    if (mode == "seams") {
        grass.seams = true;
    }
    if (mode == "mask") {
        grass.mask = true;
        grass.strips = false;
    }
    if (mode == "base") {
        grass.strips = false;
    }
    if (mode == "off" || options.meadowStyle == "off") {
        grass.enabled = false;
    }
    if (mode == "one") {
        grass.forced = 2;
        grass.wind = false;
    }
    if (mode == "two") {
        grass.forced = 1;
        grass.wind = false;
    }
    if (mode == "wind") {
        grass.forced = 1;
    }
    if (mode == "close") {
        grass.forced = 0;
    }
}

void Plants::logSizes() const {
    size_t cpu = 0, atlases = 0;
    for (auto& item : scene->patches) {
        if (!item.patch.style.profile)
            continue;
        cpu += item.storage();
        if (item.atlas) {
            bool first = true;
            for (auto& prior : scene->patches) {
                if (&prior == &item)
                    break;
                if (prior.atlas == item.atlas) {
                    first = false;
                    break;
                }
            }
            if (first)
                atlases += item.atlas->capacity();
        }
    }
    if (cpu)
        SDL_Log("Meadow before upload: %zu patch bytes, %zu shared atlas bytes", cpu, atlases);
}

void Plants::brush(const play::Session& session, double frameSeconds) {
    if (!scene || scene->patches.empty()) {
        return;
    }
    std::array<prkos::paint::GrassContact, prkos::paint::GrassMotion::actors> feet{};
    size_t used = 0;
    auto brush = [&](prkos::math::Vec2 position, double velocity, float radius) {
        auto foot = ground.toMetres(position);
        feet[used++] = {float(foot.x), float(foot.y), radius, float(velocity / play::unitsPerMetre)};
    };
    for (int i = 0; i < session.batterCount() && used < feet.size(); ++i) {
        const auto& player = session.batter(i);
        brush(player.drawnPosition, player.drawnVelocity.x, .69f);
    }
    for (int i = 0; i < session.crawlerCount() && used < feet.size(); ++i) {
        const auto& bot = session.crawler(i);
        const auto& pose = bot.drawnPose();
        double floor = pose.position.y;
        for (const auto& leg : pose.legs) {
            floor = std::max(floor, leg.foot.y);
        }
        brush({pose.position.x, floor}, bot.state.driveVelocity.x, .98f);
    }
    auto start = SDL_GetTicksNS();
    scene->grass.motion.advance(feet, frameSeconds, scene->patches);
    brushMs = (SDL_GetTicksNS() - start) * 1e-6;
}

void Plants::bend(const play::Session& session) {
    // Moving characters brush the foreground. This is purely visual and follows the drawn pose.
    auto& contacts = scene->view.contacts;
    contacts = {};
    size_t next = 0;
    auto brush = [&](prkos::math::Vec2 position, double speed, double radius) {
        if (next < contacts.size()) {
            auto point = ground.toMetres(position);
            double strength = std::clamp(speed / (6 * play::unitsPerMetre), -.5, .5);
            contacts[next++] = {{point.x, point.y}, radius, strength};
        }
    };
    for (int i = 0; i < session.batterCount(); ++i) {
        const auto& player = session.batter(i);
        brush(player.drawnPosition, player.drawnVelocity.x, .48);
    }
    for (int i = 0; i < session.crawlerCount(); ++i) {
        const auto& bot = session.crawler(i);
        const auto position = bot.drawnPose().position;
        brush({position.x, position.y}, bot.state.driveVelocity.x, 1.1);
    }
}

void Plants::drawBehind(prkos::paint::Backdrop& level, const play::Session& session,
                        const prkos::Camera& view, const prkos::Viewport& viewport, double seconds,
                        const prkos::paint::Appearance& look) {
    if (!scene) {
        return;
    }
    scene->place(view, viewport, options.grassLab && !options.capture.empty() ? 2. : seconds);
    level.layerLight =
        look.sky ? std::clamp(.45f * look.sky->ambient + .55f * look.sky->direct, .18f, 1.f) : 1.f;
    if (!scene->patches.empty()) {
        level.layerLight = std::pow(level.layerLight, 1 / 2.2f);
        pass = renderer->grassPass(*scene);
        level.grass = &pass;
    }
    if (scene->view.walkSpan > 0 && (!options.grassLab || scene->grass.enabled)) {
        bend(session);
        level.behindModels = renderer->drawField(*scene, view, viewport, prkos::vegetation::Plane::Back);
        if (scene->view.meadow) {
            level.beforeFrontGrass = renderer->drawField(*scene, view, viewport);
        }
    }
}

void Plants::drawBefore(const prkos::paint::Backdrop& level, const prkos::Camera& view,
                        const prkos::Viewport& viewport) {
    if (scene && !scene->view.meadow && (!options.grassLab || scene->grass.enabled)) {
        auto* texture = renderer->drawField(*scene, view, viewport);
        if (texture) {
            const auto illumination = level.layerLight;
            checkSdl(SDL_SetTextureColorModFloat(texture, illumination, illumination, illumination),
                     "Apply daylight to plants");
            checkSdl(SDL_RenderTexture(graphics.renderer(), texture, nullptr, nullptr),
                     "Draw level vegetation");
        }
    }
}

prkos::paint::GrassStats Plants::stats() const {
    return renderer ? renderer->grassStats() : prkos::paint::GrassStats{};
}
} // namespace seedAndSprocket
