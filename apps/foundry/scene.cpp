#include "scene.hpp"
#include <array>
#include <cmath>

namespace foundry {
Scene::Scene() {
    const std::array<riot::WorldPoint, 7> controls{
        {{-7, 1.5}, {-5, 1.5}, {-3, 0}, {-1, 0}, {1, 0}, {3, -1.25}, {7, -1.25}}};
    profile = riot::merge_collinear(controls);
    for (int x = -7; x <= 7; ++x) {
        samples.push_back({double(x), riot::sample_surface(profile, x).value()});
    }
    const riot::ModulePlacement fixture{
        u"test fixture", {-1, 0}, 0, {{u"left", {-0.798, -0.1512}}, {u"right", {0.798, -0.1512}}}};
    mounts = riot::placed_anchors({}, std::span{&fixture, 1});
}

namespace {
void color(SDL_Renderer* renderer, SDL_Color value) {
    check_sdl(SDL_SetRenderDrawColor(renderer, value.r, value.g, value.b, value.a), "Set drawing color");
}

SDL_FPoint project(const riot::Camera& camera, const riot::Viewport& viewport, riot::WorldPoint point) {
    const auto pixel = camera.project(point, viewport);
    return {static_cast<float>(pixel.x), static_cast<float>(pixel.y)};
}

void line(SDL_Renderer* renderer, SDL_FPoint a, SDL_FPoint b) {
    check_sdl(SDL_RenderLine(renderer, a.x, a.y, b.x, b.y), "Draw line");
}

void fill(SDL_Renderer* renderer, SDL_FRect rectangle) {
    check_sdl(SDL_RenderFillRect(renderer, &rectangle), "Draw rectangle");
}
} // namespace

void draw_scene(Graphics& graphics, const Scene& scene, const riot::Camera& camera,
                const riot::Viewport& viewport, bool show_help, float display_scale) {
    auto* renderer = graphics.renderer.get();
    const float width = static_cast<float>(viewport.pixel_width);
    const float height = static_cast<float>(viewport.pixel_height);
    color(renderer, {18, 28, 34, 255});
    check_sdl(SDL_RenderClear(renderer), "Clear canvas");
    const auto top_left = camera.unproject({0, 0}, viewport);
    const auto bottom_right = camera.unproject({width, height}, viewport);
    color(renderer, {35, 52, 59, 255});
    for (double x = std::ceil(top_left.x); x <= bottom_right.x; ++x) {
        const float screen_x = project(camera, viewport, {x, 0}).x;
        line(renderer, {screen_x, 0}, {screen_x, height});
    }
    for (double y = std::ceil(top_left.y); y <= bottom_right.y; ++y) {
        const float screen_y = project(camera, viewport, {0, y}).y;
        line(renderer, {0, screen_y}, {width, screen_y});
    }

    // A translucent profile strip, sampled markers and the registered sprite overlap in painter order.
    check_sdl(SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND), "Enable canvas blending");
    for (std::size_t i = 1; i < scene.profile.size(); ++i) {
        const auto a = scene.profile[i - 1], b = scene.profile[i];
        const auto start = project(camera, viewport, a), end = project(camera, viewport, b);
        const SDL_FColor upper{0.18f, 0.55f, 0.51f, 0.75f}, lower{0.12f, 0.33f, 0.34f, 0.25f};
        const std::array<SDL_Vertex, 4> strip{{{start, upper, {}},
                                               {end, upper, {}},
                                               {project(camera, viewport, {b.x, b.y + 0.6}), lower, {}},
                                               {project(camera, viewport, {a.x, a.y + 0.6}), lower, {}}}};
        const int indices[]{0, 1, 2, 0, 2, 3};
        check_sdl(SDL_RenderGeometry(renderer, nullptr, strip.data(), 4, indices, 6), "Draw metric strip");
        color(renderer, {116, 221, 194, 255});
        line(renderer, start, end);
    }
    for (auto sample : scene.samples) {
        const auto position = project(camera, viewport, sample);
        fill(renderer, {position.x - 2, position.y - 2, 5, 5});
    }
    const auto origin = project(camera, viewport, {-1, 0});
    const float scale = static_cast<float>(camera.pixels_per_meter(viewport));
    // Catalog registration: 2.1 x 0.42 m, bottom-center pivot.
    const SDL_FRect plate{origin.x - 1.05f * scale, origin.y - .42f * scale, 2.1f * scale, .42f * scale};
    if (graphics.sprite_state) {
        check_sdl(SDL_SetGPURenderState(renderer, graphics.sprite_state.get()), "Bind sprite shader");
    }
    check_sdl(SDL_RenderTexture(renderer, graphics.sprite.get(), nullptr, &plate), "Draw registered texture");
    if (graphics.sprite_state) {
        check_sdl(SDL_SetGPURenderState(renderer, nullptr), "Restore standard render state");
    }
    color(renderer, {245, 184, 91, 255});
    for (const auto& mount : scene.mounts) {
        const auto position = project(camera, viewport, mount.position);
        line(renderer, {position.x - 5, position.y}, {position.x + 5, position.y});
        line(renderer, {position.x, position.y - 5}, {position.x, position.y + 5});
    }

    // HUD coordinates are logical UI units; the drawing scale is restored before the next world pass.
    check_sdl(SDL_SetRenderScale(renderer, display_scale, display_scale), "Scale interface");
    color(renderer, {12, 21, 26, 245});
    fill(renderer, {0, 0, width / display_scale, 40});
    fill(renderer, {0, height / display_scale - 30, width / display_scale, 30});
    color(renderer, {228, 235, 231, 255});
    check_sdl(SDL_RenderDebugText(renderer, 16, 16, "FOUNDRY   /   Metric profile"), "Draw scene title");
    check_sdl(SDL_RenderDebugText(renderer, width / display_scale - 124, 16, "Controls [F1]"),
              "Draw controls hint");
    check_sdl(SDL_RenderDebugTextFormat(renderer, 16, height / display_scale - 19,
                                        "Grid 1 m   |   Zoom %.2fx   |   %s", camera.zoom,
                                        graphics.backend.c_str()),
              "Draw viewport status");
    if (show_help) {
        color(renderer, {18, 36, 42, 248});
        fill(renderer, {12, 48, 360, 75});
        color(renderer, {220, 233, 228, 255});
        check_sdl(SDL_RenderDebugText(renderer, 24, 60, "Middle drag / arrows   Pan the view"),
                  "Draw pan help");
        check_sdl(SDL_RenderDebugText(renderer, 24, 77, "Wheel   Zoom around the pointer"), "Draw zoom help");
        check_sdl(SDL_RenderDebugText(renderer, 24, 94, "Home   Reset view     Esc   Close"),
                  "Draw shortcut help");
    }
    check_sdl(SDL_SetRenderScale(renderer, 1, 1), "Restore physical pixel coordinates");
}
} // namespace foundry
