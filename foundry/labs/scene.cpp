#include "scene.hpp"
#include <array>
#include <cmath>

namespace foundry {
namespace {
// The metric fixture uses the foot plate's bottom-center pivot for both its image and its sockets.
constexpr prkos::WorldPoint plateOriginM{-1, 0};
constexpr float plateWidthM = 2.1f;
constexpr float plateHeightM = 0.42f;
} // namespace

Scene::Scene() {
    const std::array<prkos::WorldPoint, 7> controls{
        {{-7, 1.5}, {-5, 1.5}, {-3, 0}, {-1, 0}, {1, 0}, {3, -1.25}, {7, -1.25}}};
    profile = prkos::mergeCollinear(controls);
    for (int x = -7; x <= 7; ++x) {
        samples.push_back({double(x), prkos::sampleSurface(profile, x).value()});
    }
    // Socket offsets are measured from the same pivot in local meters.
    const prkos::ModulePlacement fixture{
        u"test fixture", plateOriginM, 0, {{u"left", {-0.798, -0.1512}}, {u"right", {0.798, -0.1512}}}};
    mounts = prkos::placedAnchors({}, std::span{&fixture, 1});
}

namespace {
void color(SDL_Renderer* renderer, SDL_Color value) {
    checkSdl(SDL_SetRenderDrawColor(renderer, value.r, value.g, value.b, value.a), "Set drawing color");
}

SDL_FPoint project(const prkos::Camera& camera, const prkos::Viewport& viewport, prkos::WorldPoint point) {
    const auto pixel = camera.project(point, viewport);
    return {static_cast<float>(pixel.x), static_cast<float>(pixel.y)};
}

void line(SDL_Renderer* renderer, SDL_FPoint a, SDL_FPoint b) {
    checkSdl(SDL_RenderLine(renderer, a.x, a.y, b.x, b.y), "Draw line");
}

void fill(SDL_Renderer* renderer, SDL_FRect rectangle) {
    checkSdl(SDL_RenderFillRect(renderer, &rectangle), "Draw rectangle");
}
} // namespace

void drawScene(const Graphics& graphics, const Scene& scene, const prkos::Camera& camera,
               const prkos::Viewport& viewport, bool showHelp, float displayScale) {
    auto* renderer = graphics.drawTarget();
    const float width = static_cast<float>(viewport.pixelWidth);
    const float height = static_cast<float>(viewport.pixelHeight);
    color(renderer, {18, 28, 34, 255});
    checkSdl(SDL_RenderClear(renderer), "Clear canvas");
    const auto topLeft = camera.unproject({0, 0}, viewport);
    const auto bottomRight = camera.unproject({width, height}, viewport);
    color(renderer, {35, 52, 59, 255});
    for (double x = std::ceil(topLeft.x); x <= bottomRight.x; ++x) {
        const float screenX = project(camera, viewport, {x, 0}).x;
        line(renderer, {screenX, 0}, {screenX, height});
    }
    for (double y = std::ceil(topLeft.y); y <= bottomRight.y; ++y) {
        const float screenY = project(camera, viewport, {0, y}).y;
        line(renderer, {0, screenY}, {width, screenY});
    }

    // A translucent profile strip, sampled markers and the registered sprite overlap in painter order.
    checkSdl(SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND), "Enable canvas blending");
    for (std::size_t i = 1; i < scene.profile.size(); ++i) {
        const auto startM = scene.profile[i - 1];
        const auto endM = scene.profile[i];
        const auto start = project(camera, viewport, startM);
        const auto end = project(camera, viewport, endM);
        const SDL_FColor upper{0.18f, 0.55f, 0.51f, 0.75f}, lower{0.12f, 0.33f, 0.34f, 0.25f};
        const std::array<SDL_Vertex, 4> strip{
            {{start, upper, {}},
             {end, upper, {}},
             {project(camera, viewport, {endM.x, endM.y + 0.6}), lower, {}},
             {project(camera, viewport, {startM.x, startM.y + 0.6}), lower, {}}}};
        const int indices[]{0, 1, 2, 0, 2, 3};
        checkSdl(SDL_RenderGeometry(renderer, nullptr, strip.data(), 4, indices, 6), "Draw metric strip");
        color(renderer, {116, 221, 194, 255});
        line(renderer, start, end);
    }
    for (auto sample : scene.samples) {
        const auto position = project(camera, viewport, sample);
        fill(renderer, {position.x - 2, position.y - 2, 5, 5});
    }
    const auto pivot = project(camera, viewport, plateOriginM);
    const float pixelsPerMeter = static_cast<float>(camera.pixelsPerMeter(viewport));
    const float plateWidthPx = plateWidthM * pixelsPerMeter;
    const float plateHeightPx = plateHeightM * pixelsPerMeter;
    const SDL_FRect plate{pivot.x - 0.5f * plateWidthPx, pivot.y - plateHeightPx, plateWidthPx,
                          plateHeightPx};
    graphics.drawPlate(plate);
    color(renderer, {245, 184, 91, 255});
    for (const auto& mount : scene.mounts) {
        const auto position = project(camera, viewport, mount.position);
        line(renderer, {position.x - 5, position.y}, {position.x + 5, position.y});
        line(renderer, {position.x, position.y - 5}, {position.x, position.y + 5});
    }

    // HUD coordinates are logical UI units; the drawing scale is restored before the next world pass.
    checkSdl(SDL_SetRenderScale(renderer, displayScale, displayScale), "Scale interface");
    color(renderer, {12, 21, 26, 245});
    fill(renderer, {0, 0, width / displayScale, 40});
    fill(renderer, {0, height / displayScale - 30, width / displayScale, 30});
    color(renderer, {228, 235, 231, 255});
    checkSdl(SDL_RenderDebugText(renderer, 16, 16, "FOUNDRY   /   Metric profile"), "Draw scene title");
    checkSdl(SDL_RenderDebugText(renderer, width / displayScale - 124, 16, "Controls [F1]"),
             "Draw controls hint");
    checkSdl(SDL_RenderDebugTextFormat(renderer, 16, height / displayScale - 19,
                                       "Grid 1 m   |   Zoom %.2fx   |   %s", camera.zoom,
                                       graphics.backendName().c_str()),
             "Draw viewport status");
    if (showHelp) {
        color(renderer, {18, 36, 42, 248});
        fill(renderer, {12, 48, 360, 75});
        color(renderer, {220, 233, 228, 255});
        checkSdl(SDL_RenderDebugText(renderer, 24, 60, "Middle drag / arrows   Pan the view"),
                 "Draw pan help");
        checkSdl(SDL_RenderDebugText(renderer, 24, 77, "Wheel   Zoom around the pointer"), "Draw zoom help");
        checkSdl(SDL_RenderDebugText(renderer, 24, 94, "Home   Reset view     Esc   Close"),
                 "Draw shortcut help");
    }
    checkSdl(SDL_SetRenderScale(renderer, 1, 1), "Restore physical pixel coordinates");
}
} // namespace foundry
