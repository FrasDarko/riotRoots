#include "atlas/state.hpp"
#include "prkos/platform/sdl.hpp"
#include <algorithm>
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
void Runtime::State::compose(const Scene& scene) {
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
    const auto& products = pool.advance(c, int(controls.get(F::Budget)), recorder.live(), frame.revision);
    auto sum = [](const auto& a) { return std::accumulate(a.begin(), a.end(), 0u); };
    frame.active = unsigned(pool.stats.particles);
    frame.born = sum(pool.stats.born);
    frame.rejected = sum(pool.stats.rejected);
    frame.granted = frame.born + frame.rejected;
    frame.requested = frame.granted + sum(pool.stats.thinned);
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
    // The preview uses the existing 2D compositor. It never waits on the reference HDR renderer.
    if (pool.medium().hasSmoke() && !pool.solo) {
        auto& density = pool.medium().density();
        auto& map = pool.medium().densityGrid().map;
        if (!densityTexture) {
            densityTexture.reset(SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32,
                                                   SDL_TEXTUREACCESS_STREAMING, density.size.width,
                                                   density.size.height));
            if (densityTexture) {
                SDL_SetTextureBlendMode(densityTexture.get(), SDL_BLENDMODE_BLEND);
            }
        }
        void* pixels = nullptr;
        int pitch = 0;
        if (densityTexture && SDL_LockTexture(densityTexture.get(), nullptr, &pixels, &pitch)) {
            for (int y = 0; y < density.size.height; ++y) {
                auto* row = static_cast<Uint8*>(pixels) + y * pitch;
                for (int x = 0; x < density.size.width; ++x) {
                    row[x * 4] = 130;
                    row[x * 4 + 1] = 148;
                    row[x * 4 + 2] = 167;
                    row[x * 4 + 3] = Uint8(std::clamp(density.at(x, y) * 52, 0.f, 120.f));
                }
            }
            SDL_UnlockTexture(densityTexture.get());
            auto origin = project({map.area.left, map.area.top});
            SDL_FRect rect{float(origin.x), float(origin.y), float(map.area.width() * scale),
                           float(map.area.height() * scale)};
            SDL_RenderTexture(renderer, densityTexture.get(), nullptr, &rect);
        }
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
    if (placing || armWall) {
        auto at = ui::GetMousePos();
        list->AddCircle(at, 14, IM_COL32(79, 222, 193, 255), 24, 2);
        list->AddText({at.x + 18, at.y}, IM_COL32_WHITE, placing ? "Spawn on play plane" : "Place test wall");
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
    if (!ui::BeginTabBar("effects", ImGuiTabBarFlags_FittingPolicyScroll)) {
        return;
    }
    if (ui::BeginTabItem("Emitters")) {
        ui::BeginDisabled(bool(stress.saved));
        emitters();
        ui::EndDisabled();
        ui::EndTabItem();
    }
    if (ui::BeginTabItem("Particles")) {
        particleStats();
        ui::EndTabItem();
    }
    if (ui::BeginTabItem("Debug")) {
        section("Play plane  /  CPU simulation");
        ui::Checkbox("Instance bounds", &showBounds);
        if (ui::Button(effects->obstacle ? "Remove test wall" : "Place test wall")) {
            if (effects->obstacle) {
                send(F::Obstacle);
            } else {
                armWall = true;
                placing = false;
            }
        }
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
        ui::TextWrapped(
            "Sprite preview uses SDL. R-HRC lighting and full HDR composition require MichelsonMorley.");
        ui::EndTabItem();
    }
    if (ui::BeginTabItem("Stress")) {
        stressPanel();
        ui::EndTabItem();
    }
    ui::EndTabBar();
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
    if (ui::Button(placing ? "Cancel placement" : "Spawn at pointer")) {
        placing = !placing;
        armWall = false;
    }
    ui::SameLine();
    if (ui::Button("Centre")) {
        spawn(snapshot.camera.center);
    }
    section("Instances");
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
        if (e.demand > e.granted || e.capacity) {
            ui::TextColored(amber, "Policy -%d   capacity -%d", e.demand - e.granted, e.capacity);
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
    if (effects->ids.empty() || effects->ids[size_t(definition)] != "furnace-burst" ||
        controls.get(F::Pause) || scenario) {
        return Status::Unsupported;
    }
    auto test = std::make_unique<Preview>(assets);
    stress = {};
    stress.origin = snapshot.camera.center;
    stress.automatic = automatic;
    stress.started = beginNs;
    test->session = beginNs;
    stress.saved = std::move(effects);
    effects = std::move(test);
    stress.result = "Running";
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
    run.elapsed += dt;
    auto& frames = recorder.live().frames;
    if (frames.count && run.stage) {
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
    int copies = 1 << run.stage;
    effects->clear();
    const auto found = std::ranges::find(effects->ids, "furnace-burst");
    if (found == effects->ids.end()) {
        stopStress("Missing definition");
        return;
    }
    int id = int(found - effects->ids.begin());
    auto def = effects->definition(id);
    run.safe = def && def->cost.maxParticles > 0
                   ? std::min(Preview::maxInstances, effects->capacity / def->cost.maxParticles)
                   : 0;
    copies = std::min(copies, run.safe);
    if (copies <= run.issued) {
        stopStress("Safe limit");
        return;
    }
    for (int i = 0; i < copies; ++i) {
        auto cmd = controls.make(F::Spawn, 0, {}, id);
        cmd.position = run.origin;
        cmd.seed = unsigned(42 + i);
        if (controls.post(cmd) != Status::Pending) {
            stopStress("Queue full");
            return;
        }
    }
    run.issued = copies;
    ++run.stage;
}
void Runtime::State::stressPanel() {
    section("Furnace burst  /  isolated pool");
    ui::TextWrapped("Fixed seed 42. Up to four 1.5 s stages. Increase the instance count only. A 250 ms "
                    "frame or pool rejection aborts the run.");
    ui::Text("Pool limit %d   /   hard stop 15 s", effects->capacity);
    if (!stress.saved) {
        ui::BeginDisabled(effects->ids.empty() || effects->ids[size_t(definition)] != "furnace-burst");
        if (ui::Button("Hold quality")) {
            send(F::Stress);
        }
        ui::SameLine();
        if (ui::Button("AUTO")) {
            send(F::Stress, 1);
        }
        ui::EndDisabled();
        ui::TextDisabled("Select furnace-burst in Emitters.");
    } else if (ui::Button("Stop test")) {
        send(F::Stress);
    }
    ui::TextColored(mint, "%s   /   %.2f s", stress.result, stress.elapsed);
    ui::Text("Stage %d   %d of %d instances", stress.stage, stress.issued, stress.safe);
    ui::Text("Peak %d   policy loss %d", stress.peak, stress.denied);
    ui::Text("Worst %.2f ms", stress.worst);
    if (stress.firstLimit >= 0) {
        ui::Text("First intervention %.2f s", stress.firstLimit);
    }
}
} // namespace atlas
