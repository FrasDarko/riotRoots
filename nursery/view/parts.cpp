#include "view/parts.hpp"
#include <SDL3/SDL.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <imgui.h>

namespace nursery {
namespace {
void require(bool ok) {
    if (!ok) {
        throw std::runtime_error(SDL_GetError());
    }
}
constexpr auto mint = IM_COL32(178, 229, 144, 255);
constexpr auto white = IM_COL32(226, 237, 230, 255);
constexpr auto ink = IM_COL32(17, 34, 32, 235);
} // namespace
Parts::Parts(SDL_GPUDevice* gpu, SDL_Renderer* screen, const std::filesystem::path& folder)
    : device(gpu), renderer(screen), assets(folder) {}
void Parts::ensureAssets() {
    if (!materials.empty()) {
        return;
    }
    auto loaded = build::loadMaterials(assets / "materials/surfaces.json");
    using Image = std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)>;
    Image src(SDL_LoadPNG((assets / "materials/ceramic/tone.png").string().c_str()), SDL_DestroySurface);
    require(bool(src));
    Image rgba(SDL_ConvertSurface(src.get(), SDL_PIXELFORMAT_RGBA32), SDL_DestroySurface);
    require(bool(rgba));
    tone.width = unsigned(rgba->w);
    tone.height = unsigned(rgba->h);
    tone.pixels.resize(size_t(tone.width) * tone.height);
    for (unsigned y = 0; y < tone.height; ++y) {
        auto* row = static_cast<const Uint8*>(rgba->pixels) + size_t(y) * rgba->pitch;
        for (unsigned x = 0; x < tone.width; ++x) {
            tone.pixels[size_t(y) * tone.width + x] = row[4 * x];
        }
    }
    if (device) {
        painter = std::make_unique<prkos::paint::PainterlyRenderer>(device, renderer, assets);
    }
    materials = std::move(loaded);
}
void Parts::open(const std::filesystem::path& source) {
    ensureAssets();
    recipe = build::loadRecipe(source, library, materials);
    path = source;
    camera = {};
}
void Parts::prepare() {
    if (worker.valid()) {
        if (!wait && worker.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
            return;
        }
        auto next = worker.get();
        if (requested == recipe || !current || ImGui::IsMouseDown(0)) {
            if (painter) {
                auto a = painter->uploadModel(next.full);
                prkos::paint::ModelHandle b{};
                try {
                    b = painter->uploadModel(next.reduced);
                } catch (...) {
                    painter->releaseModel(a);
                    throw;
                }
                painter->releaseModel(full);
                painter->releaseModel(coarse);
                full = a;
                coarse = b;
            }
            cache = std::move(next);
            current = requested;
        }
    }
    if (current != recipe) {
        requested = recipe;
        worker = std::async(std::launch::async,
                            [this, r = requested] { return library.prepare(r, materials, tone); });
        if (wait) {
            prepare();
        }
    }
}
SDL_Texture* Parts::render(int w, int h, double scale, int lod) {
    auto& texture = lod == 1 ? front : secondary;
    if (!texture || texture->w != w || texture->h != h) {
        texture.reset(SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET, w, h));
        require(bool(texture));
    }
    auto* previous = SDL_GetRenderTarget(renderer);
    require(SDL_SetRenderTarget(renderer, texture.get()));
    try {
        SDL_SetRenderDrawColor(renderer, 27, 46, 47, 255);
        SDL_RenderClear(renderer);
        prkos::Viewport viewport{w, h, w, h};
        prkos::Camera cam{camera.centre, 1};
        cam.zoom = scale / cam.pixelsPerMeter(viewport);
        const prkos::model::JointMatrix matrix{1, 0, 0, 0, 0, -1, 0, 0, 0, 0, -1, 0};
        const prkos::paint::ModelInstance model{.model = lod == 1 ? full : coarse, .palette = {&matrix, 1}};
        painter->drawModels({&model, 1}, cam, viewport,
                            {.towardsSun = {-.42f, -.5f, .76f}, .ambient = .46f, .sun = sun, .rise = 0});
    } catch (...) {
        SDL_SetRenderTarget(renderer, previous);
        throw;
    }
    require(SDL_SetRenderTarget(renderer, previous));
    return texture.get();
}
void Parts::draw(float w, float h) {
    const auto start = ImGui::GetCursorScreenPos();
    auto& io = ImGui::GetIO();
    ImGui::InvisibleButton("Surface", {w, h});
    const bool compare = detail == 4 && painter;
    const bool handles = guides && !compare;
    constexpr float gap = 6;
    if (compare) {
        w = (w - 2 * gap) / 3;
    }
    const int mousePane = compare ? int(std::clamp((io.MousePos.x - start.x) / (w + gap), 0.f, 2.f)) : 0;
    ImVec2 a{start.x + mousePane * (w + gap), start.y};
    ImVec2 mid{a.x + w * .5f, a.y + h * .5f};
    const bool active = ImGui::IsItemActive(), hover = ImGui::IsItemHovered();
    const float fit = compare ? std::min(w * 1.22f, h * .78f) : std::min(w, h) * .78f;
    if (!camera.placed) {
        camera.centre = {recipe.bend * .5, -recipe.length * .5};
        camera.placed = true;
    }
    auto at = [&](build::Vec2 p) {
        return ImVec2{mid.x + float(p.x - camera.centre.x) * fit * camera.zoom,
                      mid.y - float(p.y + camera.centre.y) * fit * camera.zoom};
    };
    auto controls = [&](int i) {
        return i == 3 ? at({recipe.bend, recipe.length}) : at(build::handle(recipe, i));
    };
    if (!active) {
        dragging = -1;
    }
    if (hover && handles && ImGui::IsMouseClicked(0)) {
        for (int i = 0; i < 4; ++i) {
            if (i < 3 && recipe.geometry == "ellipsoid") {
                continue;
            }
            auto p = controls(i);
            if (std::hypot(p.x - io.MousePos.x, p.y - io.MousePos.y) < 13) {
                dragging = i;
            }
        }
    }
    if (active && dragging >= 0 && ImGui::IsMouseDragging(0)) {
        double x = camera.centre.x + (io.MousePos.x - mid.x) / (fit * camera.zoom);
        if (dragging == 3) {
            recipe.bend = std::clamp(x, -.7, .7);
            recipe.length =
                std::clamp(-camera.centre.y - (io.MousePos.y - mid.y) / (fit * camera.zoom), .1, 2.);
        } else {
            double t = dragging * .5;
            recipe.widths[dragging] = std::clamp((x - recipe.bend * t * t) / recipe.radius, .05, 1.8);
        }
    } else if (dragging < 0) {
        auto delta = active && ImGui::IsMouseDragging(0) ? io.MouseDelta : ImVec2{};
        camera.move(int(w), int(h), fit, {io.MousePos.x - a.x, io.MousePos.y - a.y},
                    hover ? io.MouseWheel : 0, {delta.x, delta.y}, .02, 12);
    }
    prepare();
    const double scale = camera.zoom * fit;
    const auto pixels = steps.follow(scale) * recipe.length;
    shown = !painter ? 3 : detail ? detail : pixels >= 200 ? 1 : pixels >= 64 ? 2 : 3;
    auto* draw = ImGui::GetWindowDrawList();
    for (int pane = 0; pane < (compare ? 3 : 1); ++pane) {
        const int lod = compare ? pane + 1 : shown;
        a = {start.x + pane * (w + gap), start.y};
        mid = {a.x + w * .5f, a.y + h * .5f};
        const ImVec2 b{a.x + w, a.y + h};
        draw->PushClipRect(a, b, true);
        draw->AddRectFilled(a, b, IM_COL32(27, 46, 47, 255));
        if (current && lod < 3) {
            auto* output = render(int(w), int(h), scale, lod);
            draw->AddImage(ImTextureID(output), a, b);
        } else if (current) {
            for (size_t j = 0; j < cache.projected.size(); j += 3) {
                draw->PrimReserve(3, 3);
                for (size_t k = j; k < j + 3; ++k) {
                    auto& v = cache.projected[k];
                    auto c = v.colour;
                    draw->PrimVtx(at(v.point), ImGui::GetFontTexUvWhitePixel(), ImColor(c[0], c[1], c[2]));
                }
            }
        }
        if (handles) {
            if (recipe.geometry != "ellipsoid") {
                for (int i = 0; i < 2; ++i) {
                    draw->AddLine(controls(i), controls(i + 1), IM_COL32(200, 241, 191, 145), 1.5f);
                }
            }
            for (int i = 0; i < 4; ++i) {
                if (i < 3 && recipe.geometry == "ellipsoid") {
                    continue;
                }
                auto p = controls(i);
                const auto hot = hover && std::hypot(p.x - io.MousePos.x, p.y - io.MousePos.y) < 13;
                draw->AddCircleFilled(p, hot ? 10 : 8, ink);
                draw->AddCircleFilled(p, hot ? 7 : 5, i == 3 ? IM_COL32(255, 195, 100, 255) : mint);
            }
        }
        const auto count = lod == 1   ? cache.full.triangleCount()
                           : lod == 2 ? cache.reduced.triangleCount()
                                      : cache.projected.size() / 3;
        const auto* label = lod == 1 ? "Full 3D" : lod == 2 ? "Reduced 3D" : "Projected 2D";
        char line[160];
        if (compare) {
            std::snprintf(line, sizeof(line), "%s    /    %zu tri", label, count);
        } else {
            std::snprintf(line, sizeof(line), "%s    /    %s    /    %zu triangles    /    %.1f px/m%s",
                          recipe.geometry.c_str(), label, count, scale,
                          current != recipe ? "    /    Preparing" : "");
        }
        draw->AddRectFilled({a.x + 12, a.y + 12}, {a.x + 36 + ImGui::CalcTextSize(line).x, a.y + 44}, ink, 5);
        draw->AddText({a.x + 24, a.y + 20}, white, line);
        if (handles) {
            draw->AddText({a.x + 24, b.y - 32}, mint,
                          recipe.geometry == "ellipsoid"
                              ? "Gold handle adjusts bend and length"
                              : "Green handles adjust width    /    Gold handle adjusts bend and length");
        }
        if (compare) {
            std::snprintf(line, sizeof(line), "%.1f px/m    /    %s", scale,
                          lod == 3 ? "Baked colour" : "Live lighting");
            draw->AddText({a.x + 20, b.y - 32}, mint, line);
        }
        draw->PopClipRect();
    }
}
} // namespace nursery
