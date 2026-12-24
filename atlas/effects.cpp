#include "atlas/state.hpp"
#include "prkos/platform/sdl.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <numeric>
namespace atlas {
namespace ui = ImGui;
namespace {
constexpr ImVec4 mint{.32f, .89f, .78f, 1}, ice{.50f, .76f, 1, 1}, amber{1, .72f, .33f, 1};
void section(const char* title) {
    ui::Spacing();
    ui::TextColored(ice, "%s", title);
    ui::Separator();
}
unsigned long long number(Id id) {
    return static_cast<unsigned long long>(id);
}
} // namespace
void Runtime::State::loadEffects() {
    if (!effects) {
        effects = std::make_unique<Preview>(assets);
        auto it = std::ranges::find(effects->ids, "furnace-burst");
        if (it != effects->ids.end()) {
            definition = int(it - effects->ids.begin());
        }
        stressCopies.resize(effects->ids.size());
        if (!stressCopies.empty()) {
            stressCopies[size_t(definition)] = 1;
        }
    }
}
void Runtime::State::spawn(prkos::WorldPoint at) {
    auto cmd = controls.make(F::Spawn, 0, {}, definition);
    cmd.position = at;
    cmd.seed = unsigned(seed);
    message = reason(controls.post(cmd));
}
void Runtime::State::exercise(Id tick) {
    loadEffects();
    if (scenarioStep == 0 && tick > 1) {
        spawn(snapshot.camera.center);
        ++scenarioStep;
    } else if (scenarioStep == 1 && tick >= 31) {
        send(F::Budget, 4);
        send(F::Restart, 0, 0, effects->selected);
        ++scenarioStep;
    } else if (scenarioStep == 2 && tick >= 61) {
        send(F::ResetField, 0, int(F::Budget));
        send(F::Restart, 0, 0, effects->selected);
        ++scenarioStep;
    } else if (scenarioStep == 3 && tick >= 91) {
        auto cmd = controls.make(F::Obstacle);
        cmd.position = snapshot.camera.center;
        controls.post(cmd);
        ++scenarioStep;
    } else if (scenarioStep == 4 && tick >= 121) {
        send(F::Obstacle);
        ++scenarioStep;
    } else if (scenarioStep == 5 && tick >= 135) {
        if (const auto* capture = SDL_getenv("PRKOS_ATLAS_CAPTURE");
            capture && std::string_view(capture) == "1") {
            send(F::Export);
        }
        ++scenarioStep;
    }
}
bool Runtime::State::prepareLighting(bool wait) {
    if (lightingGpu) {
        return lightingGpu->ready();
    }
    if (!warming.valid()) {
        auto* device = SDL_GetGPURendererDevice(renderer);
        if (!device) {
            lightingError = "Aether needs the SDL GPU renderer.";
            return false;
        }
        warming = std::async(std::launch::async, [device, shaders = assets / "shaders/aether"] {
            return std::make_unique<prkos::render::AetherGpu>(device, shaders);
        });
    }
    if (!wait && warming.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
        return false;
    }
    lightingGpu = warming.get();
    if (!lightingGpu->ready()) {
        lightingError = lightingGpu->error();
        return false;
    }
    return true;
}
void Runtime::State::drawFog(const fx::FrameProducts& products) {
    auto& pool = *effects;
    const auto& plan = pool.targets();
    const auto& q = pool.quality();
    const auto size = plan.composite.map.size;
    if (!prepareLighting()) {
        return;
    }
    if (!densityTexture || densityTexture->w != size.width || densityTexture->h != size.height) {
        densityTexture.reset(SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET,
                                               size.width, size.height));
        if (!densityTexture ||
            !SDL_SetTextureBlendMode(densityTexture.get(), SDL_BLENDMODE_BLEND_PREMULTIPLIED)) {
            lightingError = SDL_GetError();
            densityTexture.reset();
            return;
        }
    }
    auto* layer = static_cast<SDL_GPUTexture*>(SDL_GetPointerProperty(
        SDL_GetTextureProperties(densityTexture.get()), SDL_PROP_TEXTURE_GPU_TEXTURE_POINTER, nullptr));
    if (!layer) {
        lightingError = "No GPU texture for the Aether layer.";
        return;
    }
    // The SDL pass below owns sprites and ribbons. Send their light and density to Aether once.
    optical.frame = products.frame;
    optical.visible = products.visible;
    optical.simulated = products.simulated;
    optical.sources = products.sources;
    optical.splats = products.splats;
    // Authored flashes and splats are HDR. Match their exposure to the SDR preview lamps.
    constexpr float exposure = .02f;
    for (auto& source : optical.sources) {
        if (source.id > Preview::maxLights) {
            source.intensity *= exposure;
        }
    }
    for (auto& splat : optical.splats) {
        splat.emission = splat.emission * exposure;
        splat.density *= pool.fog().smoke;
        splat.occlusion *= q.shadows ? q.coverage : 0;
    }
    prkos::render::AetherGpuOptions options;
    options.readBack = false;
    options.reuseLighting = q.reuse;
    options.localLights = q.localLights;
    options.display.target = layer;
    options.display.deferWait = options.display.overlay = true;
    options.smokeScale = .17f * pool.fog().smoke;
    options.smokeCeiling = .53f * pool.fog().smoke;
    const auto blockers = pool.blockers();
    const prkos::render::AetherShadowBox box{pool.wall.centre, pool.wall.halfSize};
    if (blockers.light.empty()) {
        options.shadowBoxes = std::span<const prkos::render::AetherShadowBox>{};
    } else if (!q.level && q.coverage == 1 && pool.obstacle) {
        options.shadowBoxes = std::span(&box, 1);
    }
    auto result = lightingGpu->render(plan, optical, blockers, &pool.medium(), pool.lighting(), options);
    if (!result.ok) {
        lightingError = result.error;
        return;
    }
    local = result.localLights;
    reused = result.lightingReused;
    pixelShadows = result.pixelShadows;
    transferRan = result.reference.transferRan;
    residentBytes = result.residentBytes;
    lightingError.clear();
    SDL_RenderTexture(renderer, densityTexture.get(), nullptr, nullptr);
}
void Runtime::State::compose(const Scene& scene, std::optional<prkos::collision::SolidQuery> solid) {
    auto start = SDL_GetTicksNS();
    const auto& camera = scene.camera;
    const auto& view = scene.viewport;
    const auto project = [&](prkos::WorldPoint p) { return camera.project(p, view); };
    const double scale = camera.pixelsPerMeter(view);
    fx::FrameContext c{};
    c.frame = frame.key.frame;
    c.elapsedSeconds = dt;
    c.paused = dt == 0;
    c.current = {camera, view};
    c.output = {view.pixelWidth, view.pixelHeight};
    auto& pool = *effects;
    const auto& products =
        pool.advance(c, int(controls.get(F::Budget)), recorder.live(), frame.revision, solid);
    auto sum = [](const auto& a) { return std::accumulate(a.begin(), a.end(), 0u); };
    frame.active = unsigned(pool.stats.particles);
    frame.born = sum(pool.stats.born);
    frame.rejected = sum(pool.stats.rejected);
    frame.granted = pool.granted;
    frame.requested = frame.born + frame.rejected + sum(pool.stats.thinned);
    if (scenario && frame.requested >= 4) {
        SDL_Log(
            "ATLAS trace world=%llu frame=%llu tick=%llu request=%u granted=%u born=%u capacity=%u policy=%u",
            number(frame.key.world), number(c.frame), number(scene.tick), frame.requested, frame.granted,
            frame.born, frame.rejected, frame.requested - frame.granted);
    }
    SDL_BlendMode blend{};
    SDL_GetRenderDrawBlendMode(renderer, &blend);
    Uint8 r{}, g{}, b{}, a{};
    SDL_GetRenderDrawColor(renderer, &r, &g, &b, &a);
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    local = reused = pixelShadows = transferRan = false;
    if (pool.hasFog() && !pool.solo) {
        drawFog(products);
    }
    for (const auto& sprite : products.sprites) {
        auto serial = std::uint32_t(sprite.sortKey >> 40);
        auto owner =
            std::ranges::find_if(pool.items, [&](auto& i) { return i.handle && i.serial == serial; });
        const auto p = project(sprite.position);
        const auto w = float(sprite.size.x * scale), h = float(sprite.size.y * scale);
        SDL_FRect rect{float(p.x) - w * float(sprite.anchor.x), float(p.y) - h * float(sprite.anchor.y), w,
                       h};
        if (owner != pool.items.end()) {
            owner->left = std::min(owner->left, sprite.position.x - sprite.size.x * .5);
            owner->top = std::min(owner->top, sprite.position.y - sprite.size.y * .5);
            owner->right = std::max(owner->right, sprite.position.x + sprite.size.x * .5);
            owner->bottom = std::max(owner->bottom, sprite.position.y + sprite.size.y * .5);
        }
        if ((pool.solo && (owner == pool.items.end() || pool.solo != owner->handle)) || rect.x + w < 0 ||
            rect.y + h < 0 || rect.x > float(view.pixelWidth) || rect.y > float(view.pixelHeight)) {
            continue;
        }
        SDL_Texture* image = nullptr;
        SDL_FRect src{};
        if (sprite.texture >= 0) {
            auto& texture = sprite.effect->textures[size_t(sprite.texture)];
            auto [it, load] = textures.try_emplace(texture.path);
            if (load && texture.path.starts_with("effects/") &&
                texture.path.find("..") == std::string::npos) {
                prkos::platform::SdlOwner<SDL_Surface, SDL_DestroySurface> surface(
                    SDL_LoadPNG((assets / texture.path).string().c_str()));
                if (surface) {
                    it->second.reset(SDL_CreateTextureFromSurface(renderer, surface.get()));
                }
            }
            image = it->second.get();
            if (image) {
                auto uv = fx::frameRect(texture, sprite.frame.a, {image->w, image->h});
                float iw = float(image->w), ih = float(image->h);
                src = {uv.u0 * iw, uv.v0 * ih, (uv.u1 - uv.u0) * iw, (uv.v1 - uv.v0) * ih};
            }
        }
        auto colour = sprite.colour;
        if (image) {
            const bool add = sprite.blend == fx::Blend::Additive;
            SDL_SetTextureBlendMode(image, add ? SDL_BLENDMODE_ADD : SDL_BLENDMODE_BLEND);
            SDL_SetTextureColorModFloat(image, colour.r, colour.g, colour.b);
            SDL_SetTextureAlphaModFloat(image, add ? 1 : colour.a);
            SDL_RenderTextureRotated(renderer, image, &src, &rect, double(sprite.rotationRad) * 57.29578,
                                     nullptr, SDL_FLIP_NONE);
        } else {
            SDL_SetRenderDrawColorFloat(renderer, colour.r, colour.g, colour.b,
                                        sprite.blend == fx::Blend::Additive ? 1 : colour.a);
            SDL_RenderFillRect(renderer, &rect);
        }
        ++frame.visible;
        if (owner != pool.items.end()) {
            ++owner->drawn;
        }
    }
    pool.segments = 0;
    for (const auto& ribbon : products.ribbons) {
        if (pool.solo && pool.find(pool.solo)->serial != ribbon.serial) {
            continue;
        }
        SDL_SetRenderDrawColorFloat(renderer, ribbon.colour.r, ribbon.colour.g, ribbon.colour.b, 1);
        for (size_t j = 1; j < ribbon.points.size(); ++j) {
            auto p = project(ribbon.points[j - 1]), q = project(ribbon.points[j]);
            SDL_RenderLine(renderer, float(p.x), float(p.y), float(q.x), float(q.y));
            ++pool.segments;
        }
    }
    if (pool.obstacle) {
        auto p = project(pool.wall.centre);
        auto half = pool.wall.halfSize;
        SDL_FRect rect{float(p.x - half.x * scale), float(p.y - half.y * scale), float(half.x * 2 * scale),
                       float(half.y * 2 * scale)};
        SDL_SetRenderDrawColor(renderer, 41, 57, 79, 255);
        SDL_RenderFillRect(renderer, &rect);
        SDL_SetRenderDrawColor(renderer, 116, 169, 210, 255);
        SDL_RenderRect(renderer, &rect);
    }
    SDL_SetRenderDrawColor(renderer, r, g, b, a);
    SDL_SetRenderDrawBlendMode(renderer, blend);
    frame.effects = double(SDL_GetTicksNS() - start) * 1e-6;
}
void Runtime::State::debugDraw(const Scene& scene) {
    auto& cam = scene.camera;
    auto& view = scene.viewport;
    auto* list = ui::GetBackgroundDrawList();
    const auto project = [&](double x, double y) {
        auto p = cam.project({x, y}, view);
        return ImVec2{float(p.x * view.windowWidth / view.pixelWidth),
                      float(p.y * view.windowHeight / view.pixelHeight)};
    };
    if (controls.get(F::LockView)) {
        if (!reference) {
            heldView = liveView;
            original = cam;
            auto corner = cam.unproject({0, 0}, view);
            referenceHalf = {cam.center.x - corner.x, cam.center.y - corner.y};
            reference = true;
        }
        auto p = original.center;
        list->AddRect(project(p.x - referenceHalf.x, p.y - referenceHalf.y),
                      project(p.x + referenceHalf.x, p.y + referenceHalf.y), IM_COL32(255, 185, 69, 255), 0,
                      0, 3);
        frame.lines += 4;
    } else {
        reference = false;
    }
    if (placement != Placement::None) {
        auto at = ui::GetMousePos();
        list->AddCircle(at, 14, IM_COL32(79, 222, 193, 255), 24, 2);
        const char* label = placement == Placement::Emitter ? "Click to spawn  /  Esc to stop"
                            : placement == Placement::Light ? "Place light"
                                                            : "Place test wall";
        list->AddText({at.x + 18, at.y}, IM_COL32_WHITE, label);
        frame.lines += 24;
    }
    if (inspectWorld && picked) {
        const auto& box = picked->box;
        list->AddRect(project(box[0], box[1]), project(box[2], box[3]), IM_COL32(252, 189, 76, 255), 2, 0, 2);
        frame.lines += 4;
    }
    if (!effects || !showBounds) {
        return;
    }
    auto draw = [&](const Item& i) {
        if (!i.handle) {
            return;
        }
        if (frame.lines + 4 > 2048) {
            frame.omitted += 4;
            return;
        }
        bool chosen = effects->selected == i.handle;
        auto at = project(i.left, i.top);
        list->AddRect(at, project(i.right, i.bottom),
                      chosen ? IM_COL32(85, 240, 205, 245) : IM_COL32(150, 195, 247, 145), 2, 0,
                      chosen ? 2 : 1);
        if (chosen) {
            list->AddText({at.x, at.y - 20}, IM_COL32_WHITE, i.definition->id.c_str());
        }
        frame.lines += 4;
    };
    if (auto* i = effects->current()) {
        draw(*i);
    }
    for (auto& i : effects->items) {
        if (i.handle != effects->selected) {
            draw(i);
        }
    }
}
void Runtime::State::pickModel() {
    const auto& view = reference ? heldView : liveView;
    size_t start = 0;
    if (picked) {
        for (size_t n = 0; n < view.count; ++n) {
            if (view.models[n].index == picked->index) {
                start = n + 1;
                break;
            }
        }
    }
    picked.reset();
    for (size_t n = 0; n < view.count; ++n) {
        auto& m = view.models[(n + start) % view.count];
        auto& b = m.box;
        if (click.x >= b[0] && click.x <= b[2] && click.y >= b[1] && click.y <= b[3]) {
            picked = m;
            break;
        }
    }
}
void Runtime::State::inspector() {
    auto& view = reference ? heldView : liveView;
    if (picked && !reference) {
        auto models = std::span(view.models).first(view.count);
        auto it = std::ranges::find_if(
            models, [&](auto& m) { return m.asset == picked->asset && m.index == picked->index; });
        if (it == models.end()) {
            picked.reset();
        } else {
            picked = *it;
        }
    }
    ui::SetNextWindowPos({ui::GetIO().DisplaySize.x * .32f, 48}, ImGuiCond_FirstUseEver);
    ui::SetNextWindowSize({360, 350}, ImGuiCond_FirstUseEver);
    bool showing = true;
    if (ui::Begin("World inspector", &showing)) {
        ui::Checkbox("Pick model on click", &inspectWorld);
        toggle("Reference frustum", F::LockView);
        ui::Text("World %llu    %zu models    %zu omitted", number(controls.world()), view.count,
                 view.omitted);
        ui::TextDisabled("%s",
                         reference ? "Recorded visibility / live camera" : "Live camera and visibility");
        if (picked) {
            auto& m = *picked;
            ui::Text("Render slot %zu   asset %u   z %.2f m", m.index, m.asset, m.depth);
            ui::Text("Colour %s   shadow proxy %s", m.shown ? "visible" : "culled", m.shadow ? "yes" : "no");
            ui::Text("X %.2f .. %.2f   Y %.2f .. %.2f", m.box[0], m.box[2], m.box[1], m.box[3]);
        }
        ui::Checkbox("Building coverage", &mask);
        if (mask) {
            auto& grid = liveView;
            if (!grid.columns) {
                ui::TextWrapped("N/A. No proof grid produced in this view. Check SOKRAT Culling.");
            } else {
                ui::Text("Colour pass   %d x %d   current view", grid.columns, grid.rows);
                ui::TextDisabled("Blue = opaque proxy, dark = unproven");
                auto pos = ui::GetCursorScreenPos();
                float px = ui::GetContentRegionAvail().x / float(grid.columns);
                auto* list = ui::GetWindowDrawList();
                list->AddRectFilled(pos, {pos.x + px * float(grid.columns), pos.y + px * float(grid.rows)},
                                    IM_COL32(5, 14, 24, 255));
                unsigned lines = 0;
                for (int y = 0; y < grid.rows; ++y) {
                    for (int x = 0; x < grid.columns;) {
                        if (!grid.coverage[size_t(y * grid.columns + x)]) {
                            ++x;
                            continue;
                        }
                        int start = x;
                        while (x < grid.columns && grid.coverage[size_t(y * grid.columns + x)]) {
                            ++x;
                        }
                        if (++lines > 500) {
                            ++frame.omitted;
                            continue;
                        }
                        list->AddRectFilled({pos.x + px * float(start), pos.y + px * float(y)},
                                            {pos.x + px * float(x), pos.y + px * float(y + 1)},
                                            IM_COL32(85, 159, 236, 255));
                    }
                }
                ui::Dummy({1, px * float(grid.rows)});
            }
        }
    }
    ui::End();
    if (!showing) {
        inspectWorld = mask = false;
        picked.reset();
    }
}
void Runtime::State::aether() {
    loadEffects();
    const bool narrow = ui::GetContentRegionAvail().x < 26 * ui::GetFontSize();
    if (!ui::BeginTabBar("effects", ImGuiTabBarFlags_FittingPolicyResizeDown)) {
        return;
    }
    if (ui::BeginTabItem(narrow ? "FX###emitters" : "Emitters###emitters")) {
        ui::BeginDisabled(bool(stress.saved));
        emitters();
        ui::EndDisabled();
        ui::EndTabItem();
    }
    if (ui::BeginTabItem(narrow ? "Fog###fog" : "Fog & lights###fog")) {
        prepareLighting();
        ui::BeginDisabled(bool(stress.saved));
        environment();
        ui::EndDisabled();
        ui::EndTabItem();
    }
    if (ui::BeginTabItem("Quality")) {
        prepareLighting();
        ui::BeginDisabled(bool(stress.saved));
        qualityPanel();
        ui::EndDisabled();
        ui::EndTabItem();
    }
    if (ui::BeginTabItem(narrow ? "Info###particles" : "Particles###particles")) {
        particleStats();
        ui::EndTabItem();
    }
    if (ui::BeginTabItem("Debug")) {
        section("Play plane  /  CPU simulation");
        ui::Checkbox("Instance bounds", &showBounds);
        ui::BeginDisabled(bool(stress.saved));
        if (ui::Button(effects->obstacle ? "Remove test wall" : "Place test wall")) {
            if (effects->obstacle) {
                send(F::Obstacle);
            } else {
                placement = Placement::Wall;
            }
        }
        ui::EndDisabled();
        ui::TextWrapped(
            "Test wall collides with debris and covers the final image. Emission and simulation continue.");
        ui::Text("Density grid  %d x %d", effects->medium().density().size.width,
                 effects->medium().density().size.height);
        ui::Text("Debug lines %u / 2048   omitted %u", frame.lines, frame.omitted);
#ifdef PRKOS_ATLAS_DEEP
        ui::BeginDisabled(!snapshot.vegetation);
        if (ui::Button(deepEnd ? "Stop overdraw" : "Grass overdraw  /  5 s")) {
            send(F::Overdraw);
        }
        ui::EndDisabled();
#endif
        ui::TextDisabled("GPU simulation unavailable");
        ui::TextWrapped("Aether runs fog and light transfer on the GPU. SDL draws sprites and ribbons.");
        ui::EndTabItem();
    }
    if (ui::BeginTabItem("Stress")) {
        stressPanel();
        ui::EndTabItem();
    }
    ui::EndTabBar();
}
void Runtime::State::qualityPanel() {
    auto q = effects->quality();
    const auto& plan = effects->targets();
    constexpr auto clamp = ImGuiSliderFlags_AlwaysClamp;
    section("Aether  /  light transfer");
    bool changed = ui::Checkbox("Shadows", &q.shadows);
    ui::SameLine();
    ui::BeginDisabled(!q.shadows);
    changed |= ui::Checkbox("Level geometry", &q.level);
    ui::PushItemWidth(ui::GetContentRegionAvail().x * .52f);
    changed |= ui::SliderFloat("Opacity", &q.coverage, 0, 1, "%.2f", clamp);
    changed |= ui::SliderFloat("Thin walls", &q.thinKeep, 0, 1, "%.2f", clamp);
    changed |= ui::SliderFloat("Edge sharpness", &q.sharpness, 0, 32, "%.1f", clamp);
    ui::EndDisabled();
    changed |= ui::SliderFloat("Sigma plane", &q.sigmaPlane, 0, 10, "%.2f", clamp);
    changed |= ui::SliderFloat("Scatter gain", &q.scatter, 0, 10, "%.2f", clamp);
    int method = q.localLights ? 1 : 0;
    if (ui::Combo("Method", &method, "R-HRC\0Local / auto\0")) {
        q.localLights = method == 1;
        changed = true;
    }
    if (q.localLights) {
        ui::TextWrapped("Up to four disc lights. Other sources use R-HRC.");
    }
    changed |= ui::Checkbox("Reuse unchanged lighting", &q.reuse);
    section("Quality  /  Aether planner");
    changed |= ui::Combo("Profile", &q.profile, "Low\0Medium\0High\0Ultra\0");
    changed |= ui::SliderInt("Quality step", &q.step, 0, fx::qualitySteps - 1, "%d", clamp);
    ui::TextDisabled("0 = full profile, 6 = ambient only");
    const auto limit = [&](const char* name, int& value, std::span<const int> values, const char* unit) {
        char label[32];
        std::snprintf(label, sizeof label, "%d %s", value, unit);
        if (ui::BeginCombo(name, label)) {
            for (int n : values) {
                std::snprintf(label, sizeof label, "%d %s", n, unit);
                if (ui::Selectable(label, value == n)) {
                    value = n;
                    changed = true;
                }
            }
            ui::EndCombo();
        }
    };
    constexpr int grids[]{64, 96, 128, 192, 256, 384, 512}, widths[]{128, 192, 256, 384, 512, 768},
        budgets[]{8, 16, 32, 64, 128, 256};
    limit("Light grid cap", q.lightLimit, grids, "cells");
    limit("Fog resolution", q.outputWidth, widths, "px");
    limit("Memory budget", q.memoryMiB, budgets, "MiB");
    ui::PopItemWidth();
    if (ui::Button("Reset quality")) {
        q = {};
        changed = true;
    }
    if (changed) {
        auto cmd = controls.make(F::Quality);
        cmd.quality = q;
        message = reason(controls.post(cmd));
    }
    section("Current frame");
    if (warming.valid()) {
        ui::TextDisabled("Preparing Aether GPU...");
    } else if (!lightingError.empty()) {
        ui::TextWrapped("%s", lightingError.c_str());
    } else if (effects->solo || !effects->hasFog()) {
        ui::TextWrapped("%s", effects->solo ? "Solo hides the fog."
                                            : "Raise Density in Fog & lights to see shadows.");
    } else if (!plan.transferOn) {
        ui::TextWrapped("%s", plan.transferOff.c_str());
    } else if (transferRan) {
        ui::TextColored(mint, "%s  /  %d x %d%s",
                        pixelShadows ? "Local per pixel"
                        : local      ? "Local"
                                     : "R-HRC",
                        plan.light.map.size.width, plan.light.map.size.height, reused ? "  reused" : "");
    } else {
        ui::TextDisabled("Ambient fog. Add a light.");
    }
    if (plan.composite.used()) {
        ui::Text("Density %d x %d   Flow %d x %d", plan.simulation.mediumDensity.width,
                 plan.simulation.mediumDensity.height, plan.simulation.mediumVelocity.width,
                 plan.simulation.mediumVelocity.height);
        ui::Text("GPU %.1f MiB   FX %.2f ms CPU", double(residentBytes) / 1048576, frame.effects);
        if (!plan.limitedBy.empty()) {
            ui::TextWrapped("%s", plan.limitedBy.c_str());
        }
    }
}
void Runtime::State::setLight(int index, PointLight light) {
    auto cmd = controls.make(F::Light, 0, {}, index);
    cmd.light = light;
    message = reason(controls.post(cmd));
}
void Runtime::State::environment() {
    if (warming.valid()) {
        ui::TextDisabled("Preparing Aether GPU...");
    } else if (!lightingError.empty()) {
        ui::TextWrapped("%s", lightingError.c_str());
    }
    section("Fog  /  play plane");
    if (effects->solo) {
        ui::TextColored(amber, "Solo hides the shared fog.");
        if (ui::SmallButton("Show all")) {
            send(F::Solo, 0, 0, effects->solo);
        }
    }
    auto fog = effects->fog();
    constexpr auto clamp = ImGuiSliderFlags_AlwaysClamp;
    constexpr auto colourFlags = ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_NoAlpha;
    ui::PushItemWidth(ui::GetContentRegionAvail().x * .60f);
    bool changed = ui::SliderFloat("Density", &fog.density, 0, 3, "%.2f", clamp);
    if (ui::SliderFloat("Gradient", &fog.gradient, -1, 1, "%.2f / m", clamp)) {
        if (!fog.gradient) {
            fog.referenceY = 0;
        } else if (!effects->fog().gradient) {
            fog.referenceY = snapshot.camera.center.y;
        }
        changed = true;
    }
    if (fog.gradient) {
        ui::TextDisabled("Base height %.2f m", fog.referenceY);
        ui::SameLine();
        if (ui::SmallButton("Use view centre")) {
            fog.referenceY = snapshot.camera.center.y;
            changed = true;
        }
    }
    changed |= ui::SliderFloat("Smoke", &fog.smoke, 0, 3, "%.2fx", clamp);
    changed |= ui::ColorEdit3("Fog colour", fog.colour.data(), colourFlags);
    ui::SameLine();
    if (ui::SmallButton("Reset fog")) {
        fog = {};
        changed = true;
    }
    if (changed) {
        auto cmd = controls.make(F::Fog);
        cmd.fog = fog;
        message = reason(controls.post(cmd));
    }

    section("Point lights");
    const auto& lights = effects->lights;
    auto empty = std::ranges::find_if(lights, [](auto& slot) { return !slot; });
    const int count = int(std::ranges::count_if(lights, [](auto& slot) { return bool(slot); }));
    if (count && !lights[size_t(lightSlot)] && placement != Placement::Light) {
        lightSlot = int(std::ranges::find_if(lights, [](auto& slot) { return bool(slot); }) - lights.begin());
    }
    ui::Text("%d / %d   Preview lights take priority", count, Preview::maxLights);
    if (placement == Placement::Light) {
        ui::TextColored(mint, "Click in the world to place light %d", lightSlot + 1);
        if (ui::Button("Cancel placement")) {
            placement = Placement::None;
        }
    } else {
        ui::BeginDisabled(empty == lights.end());
        if (ui::Button("Add at pointer")) {
            lightSlot = int(empty - lights.begin());
            placement = Placement::Light;
        }
        ui::SameLine();
        if (ui::Button("Add at centre")) {
            lightSlot = int(empty - lights.begin());
            placement = Placement::None;
            setLight(lightSlot, {.position = snapshot.camera.center});
        }
        ui::EndDisabled();
    }
    bool first = true;
    for (int j = 0; j < Preview::maxLights; ++j) {
        if (!lights[size_t(j)]) {
            continue;
        }
        if (!first) {
            ui::SameLine();
        }
        first = false;
        ui::PushID(j);
        char label[8];
        std::snprintf(label, sizeof label, "#%d", j + 1);
        if (ui::RadioButton(label, lightSlot == j)) {
            lightSlot = j;
            placement = Placement::None;
        }
        ui::PopID();
    }
    if (const auto& current = lights[size_t(lightSlot)]) {
        ui::PushID(lightSlot);
        auto light = *current;
        float xy[] = {float(light.position.x), float(light.position.y)};
        changed = ui::DragFloat2("X / Y", xy, .02f, 0, 0, "%.2f m");
        if (changed) {
            light.position = {xy[0], xy[1]};
        }
        changed |= ui::SliderFloat("Strength", &light.strength, 0, 10, "%.2f", clamp);
        changed |= ui::SliderFloat("Reach", &light.reachM, .1f, 20, "%.1f m", clamp);
        changed |= ui::SliderFloat("Source radius", &light.radiusM, .01f, 1, "%.2f m", clamp);
        changed |= ui::ColorEdit3("Light colour", light.colour.data(), colourFlags);
        if (changed) {
            setLight(lightSlot, light);
        }
        if (ui::Button("Move to pointer")) {
            placement = Placement::Light;
        }
        ui::SameLine();
        if (ui::Button("Remove light")) {
            placement = Placement::None;
            send(F::RemoveLight, 0, lightSlot);
        }
        ui::PopID();
    }
    ui::PopItemWidth();
}
void Runtime::State::emitters() {
    auto& pool = *effects;
    if (pool.ids.empty()) {
        ui::TextColored(amber, "No valid effects");
        return;
    }
    section("Preview  /  play plane");
    ui::SetNextItemWidth(-1);
    if (ui::BeginCombo("##asset", pool.ids[size_t(definition)].c_str())) {
        for (size_t i = 0; i < pool.ids.size(); ++i) {
            if (ui::Selectable(pool.ids[i].c_str(), definition == int(i))) {
                definition = int(i);
            }
        }
        ui::EndCombo();
    }
    ui::SetNextItemWidth(116);
    ui::InputInt("Seed", &seed);
    if (ui::Button(placement == Placement::Emitter ? "Stop placing (Esc)" : "Spawn at pointer")) {
        placement = placement == Placement::Emitter ? Placement::None : Placement::Emitter;
    }
    ui::SameLine();
    if (ui::Button("Centre")) {
        spawn(snapshot.camera.center);
    }
    section("Instances");
    if (pool.stats.instances >= Preview::maxInstances) {
        ui::TextColored(amber, "Pool full  /  %d instances", Preview::maxInstances);
        if (ui::SmallButton("Clear ended")) {
            for (const auto& i : pool.items) {
                if (i.handle && i.expired && !i.repeats) {
                    send(F::Kill, 0, 0, i.handle);
                }
            }
        }
    }
    ui::SetNextItemWidth(-1);
    ui::InputTextWithHint("##filter", "Filter by asset or ID", filter, sizeof filter);
    std::array<int, Preview::maxInstances> visibleItems{};
    int count = 0;
    for (auto& item : pool.items) {
        if (!item.handle) {
            continue;
        }
        char label[144];
        std::snprintf(label, sizeof label, "#%u %s", item.handle.index, item.definition->id.c_str());
        if (!filter[0] || std::strstr(label, filter)) {
            visibleItems[size_t(count++)] = int(item.handle.index);
        }
    }
    if (count == 0) {
        ui::TextDisabled("No matching instances");
    } else {
        if (ui::BeginChild("instances", {0, std::min(count, 4) * ui::GetTextLineHeightWithSpacing()})) {
            ImGuiListClipper clip;
            clip.Begin(count);
            while (clip.Step()) {
                for (int n = clip.DisplayStart; n < clip.DisplayEnd; ++n) {
                    auto& i = pool.items[size_t(visibleItems[size_t(n)])];
                    char label[160];
                    std::snprintf(label, sizeof label, "#%u.%u   %s   /   %s", i.handle.index,
                                  i.handle.generation, i.definition->id.c_str(),
                                  i.expired    ? "ended"
                                  : i.paused   ? "paused"
                                  : i.stopping ? "stopping"
                                               : "live");
                    if (ui::Selectable(label, pool.selected == i.handle)) {
                        pool.selected = i.handle;
                        selected.reset();
                    }
                }
            }
        }
        ui::EndChild();
    }
    auto* entry = pool.current();
    if (!entry) {
        if (pool.selected) {
            ui::TextColored(amber, "Expired selection");
        }
        return;
    }
    auto& i = *entry;
    auto h = i.handle;
    auto action = [&](const char* label, F op) {
        if (ui::Button(label)) {
            send(op, 0, 0, h);
        }
    };
    ui::TextColored(mint, "#%u.%u   %d active   %d drawn", h.index, h.generation, i.active, i.drawn);
    action("Burst", F::Restart);
    ui::SameLine();
    action(i.paused ? "Resume" : "Pause", i.paused ? F::Resume : F::Freeze);
    ui::SameLine();
    action("Stop emission", F::Stop);
    action("Kill preview", F::Kill);
    ui::SameLine();
    action(pool.solo == h ? "Show all" : "Solo", F::Solo);
    ui::SameLine();
    action("Reload", F::Reload);
    if (pool.solo) {
        ui::TextDisabled("Solo hides other geometry and shared fog. Simulation continues.");
    }
    if (ui::TreeNode("Loop and identity")) {
        ui::Text("Seed %u   priority %d", i.seed, i.definition->cost.priority);
        ui::Text("Position %.2f, %.2f m", i.at.x, i.at.y);
        ui::Text("Bounds %.2f x %.2f m", i.right - i.left, i.bottom - i.top);
        for (auto& e : i.definition->emitters) {
            ui::BulletText("%s", e.id.c_str());
        }
        ui::SliderFloat("Interval", &loopSeconds, .15f, 10, "%.2f s");
        ui::SliderInt("Repeats", &loopLimit, 1, 100);
        if (ui::Button("Loop")) {
            send(F::Loop, loopSeconds, loopLimit, h);
        }
        ui::SameLine();
        ui::Text("%d remaining", i.repeats);
        ui::TreePop();
    }
    section("Instance parameters");
    auto& params = i.definition->parameters;
    for (size_t j = 0; j < params.size(); ++j) {
        auto& p = params[j];
        ui::PushID(int(j));
        ui::BeginDisabled(!p.tunable);
        float value = float(i.edits[j].value_or(p.defaultValue));
        ui::SetNextItemWidth(ui::GetContentRegionAvail().x * .48f);
        if (ui::SliderFloat("##value", &value, float(p.minimum), float(p.maximum), "%.2f")) {
            send(F::Parameter, std::clamp(double(value), p.minimum, p.maximum), int(j), h);
        }
        if (ui::IsItemHovered()) {
            ui::SetTooltip("Asset %.2f   Effective %.2f %s\nRestart a burst to apply birth values.",
                           p.defaultValue, i.effective[j], p.unit.c_str());
        }
        ui::SameLine();
        if (ui::SmallButton("R")) {
            send(F::ResetField, 0, int(j), h);
        }
        ui::SameLine();
        ui::Text("%s %s", p.name.c_str(), p.unit.c_str());
        ui::EndDisabled();
        ui::PopID();
    }
    if (ui::Button("Reset Aether")) {
        send(F::ResetModule, 0, int(Module::Aether));
    }
    ui::SameLine();
    if (ui::Button("Copy JSON Patch")) {
        auto patch = pool.parameterPatch(h);
        message = SDL_SetClipboardText(patch.c_str()) ? "Copied parameter patch" : "Clipboard unavailable";
    }
    if (ui::IsItemHovered()) {
        ui::SetTooltip("Copy a guarded diff of parameter defaults for review in MichelsonMorley.");
    }
    if (pool.removed) {
        ui::TextColored(amber, "%d incompatible edits lost", pool.removed);
    }
    trace();
}
void Runtime::State::trace() {
    section("SOKRAT  >  Aether");
    if (!effects || !effects->current()) {
        ui::TextDisabled("Select an instance");
        return;
    }
    auto h = effects->selected;
    auto& events = recorder.live().events;
    int rows = 0;
    for (size_t k = events.count; k > 0 && rows < 8; --k) {
        auto& e = events[k - 1];
        if (e.session != effects->session || e.instance != h ||
            (selected && e.frame != selected->key.frame)) {
            continue;
        }
        ui::PushID(int(k));
        if (rows++ == 0) {
            ui::TextDisabled("Frame / FX tick    ask > grant > born");
        }
        char text[120];
        std::snprintf(text, sizeof text, "F%llu / %llu   E%d     %d  >  %d  >  %d", number(e.frame),
                      number(e.tick), e.emitter, e.demand, e.granted, e.born);
        if (ui::Selectable(text)) {
            for (size_t j = recorder.live().frames.count; j > 0; --j) {
                if (recorder.live().frames[j - 1].key.frame == e.frame) {
                    selected = recorder.live().frames[j - 1];
                    frozen = true;
                    break;
                }
            }
        }
        if (ui::IsItemHovered()) {
            ui::SetTooltip("Request %llu  revision %llu\n%s   Priority %d  group limit %d / tick\nPolicy -%d "
                           " capacity -%d",
                           number(e.request), number(e.revision), e.cause(), e.priority, e.limit,
                           e.demand - e.granted, e.capacity);
        }
        const int qualityLoss = e.granted - e.born - e.capacity;
        if (e.demand > e.granted || e.capacity || qualityLoss) {
            ui::TextColored(amber, "Policy -%d   quality -%d   capacity -%d", e.demand - e.granted,
                            qualityLoss, e.capacity);
        }
        ui::PopID();
    }
    if (!rows) {
        ui::TextDisabled("No births for this selection");
    }
}
void Runtime::State::particleStats() {
    auto& p = *effects;
    section("Pool  /  CPU");
    ui::Text("%d active   peak %d   cap %d", p.stats.particles, p.peak, p.capacity);
    ui::ProgressBar(float(p.stats.particles) / float(p.capacity));
    ui::Text("%d instances   %d updates", p.stats.instances, p.updates);
    ui::Text("%u sprites submitted   %d segments", frame.visible, p.segments);
    ui::Text("%d fixed steps   %d dropped", p.stats.steps, p.stats.droppedSteps);
    ui::Text("%d splats   %d light sources", p.stats.splats, p.stats.sources);
    ui::Text("Sim + compose CPU %.3f ms", frame.effects);
    ui::TextDisabled("GPU group time N/A");
    section("Births this frame");
    ui::Text("Requested %u   granted %u", frame.requested, frame.granted);
    ui::Text("Born %u   capacity loss %u", frame.born, frame.rejected);
    trace();
}
Status Runtime::State::startStress(bool automatic) {
    loadEffects();
    if (controls.get(F::Pause) || scenario) {
        return Status::Unsupported;
    }
    auto test = std::make_unique<Preview>(assets);
    if (test->ids != effects->ids) {
        return Status::BadAsset;
    }
    const auto plan = test->planStress(stressCopies);
    if (!plan.groups) {
        return Status::Capacity;
    }
    stress = {};
    stress.plan = plan;
    test->copyEnvironment(*effects);
    placement = Placement::None;
    stress.origin = snapshot.camera.center;
    stress.automatic = automatic;
    test->session = beginNs;
    stress.saved = std::move(effects);
    effects = std::move(test);
    stress.result = "Preparing Aether GPU";
    return Status::Applied;
}
void Runtime::State::stopStress(const char* why) {
    effects = std::move(stress.saved);
    stress.result = why;
    selected.reset();
    frozen = false;
    SDL_Log("ATLAS stress %s stages=%d peak=%d rejected=%d worst_ms=%.3f", why, stress.stage, stress.peak,
            stress.denied, stress.worst);
}
void Runtime::State::advanceStress() {
    auto& run = stress;
    if (!run.stage) {
        if (!prepareLighting()) {
            if (!warming.valid()) {
                stopStress("Aether GPU unavailable");
            }
            return;
        }
        run.started = beginNs;
        run.result = "Running";
    }
    auto& frames = recorder.live().frames;
    if (frames.count && run.stage) {
        run.elapsed += dt;
        auto& last = frames.last();
        run.worst = std::max(run.worst, last.ms);
        run.peak = std::max(run.peak, int(last.active));
        run.denied += int(last.requested - last.granted);
        if (last.granted < last.requested && run.firstLimit < 0) {
            run.firstLimit = run.elapsed;
        }
        if (last.ms > 250 || last.rejected || effects->stats.capacityOverflows ||
            beginNs - run.started > 15000000000ull) {
            stopStress("Safety stop");
            return;
        }
    }
    if (run.elapsed < run.stage * 1.5) {
        return;
    }
    if (run.stage >= 4) {
        stopStress("Complete");
        return;
    }
    const int groups = std::min(1 << run.stage, run.plan.groups);
    if (groups <= run.groups) {
        stopStress("Safe limit");
        return;
    }
    if (effects->startStage(stressCopies, groups, run.origin) != Status::Applied) {
        stopStress("Cannot start group");
        return;
    }
    run.groups = groups;
    ++run.stage;
}
void Runtime::State::stressPanel() {
    section("Effects per group");
    ui::TextWrapped("All copies start together at the centre of the view. Each stage adds whole groups.");
    ui::BeginDisabled(bool(stress.saved));
    for (size_t i = 0; i < stressCopies.size(); ++i) {
        ui::PushID(int(i));
        ui::SetNextItemWidth(108);
        auto& n = stressCopies[i];
        if (ui::InputInt(effects->ids[i].c_str(), &n, 1, 1)) {
            n = std::clamp(n, 0, Preview::maxInstances);
        }
        ui::PopID();
    }
    if (ui::SmallButton("Clear group")) {
        std::ranges::fill(stressCopies, 0);
    }
    ui::EndDisabled();
    const auto plan = stress.saved ? stress.plan : effects->planStress(stressCopies);
    if (plan.groups) {
        ui::Text("%d per group   /   up to %d groups", plan.instances, std::min(plan.groups, 8));
    } else {
        ui::TextColored(amber, "Choose a group within the pool limits.");
    }
    section("Run  /  isolated pool");
    ui::Text("Limit %d instances   /   %d particles", Preview::maxInstances, effects->capacity);
    ui::TextWrapped("Seed 42. Up to four 1.5 s stages. Stops on a 250 ms frame, pool rejection or 15 s.");
    if (!stress.saved) {
        ui::BeginDisabled(!plan.groups || controls.get(F::Pause) || scenario);
        if (ui::Button("Start / Hold quality")) {
            send(F::Stress);
        }
        ui::SameLine();
        if (ui::Button("Start / AUTO")) {
            send(F::Stress, 1);
        }
        ui::EndDisabled();
        if (controls.get(F::Pause)) {
            ui::TextColored(amber, "Resume simulation to start a test.");
        }
    } else if (ui::Button("Stop test")) {
        send(F::Stress);
    }
    ui::TextColored(mint, "%s   /   %.2f s", stress.result, stress.elapsed);
    ui::Text("Stage %d   Groups %d   Instances %d", stress.stage, stress.groups,
             stress.groups * stress.plan.instances);
    ui::Text("Peak %d   policy loss %d", stress.peak, stress.denied);
    ui::Text("Worst %.2f ms", stress.worst);
    if (stress.firstLimit >= 0) {
        ui::Text("First intervention %.2f s", stress.firstLimit);
    }
}
} // namespace atlas
