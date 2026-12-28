#include "atlas/metrics.hpp"
#include "atlas/state.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace atlas {
namespace ui = ImGui;
namespace {
constexpr ImVec4 mint{.32f, .89f, .78f, 1}, ice{.50f, .76f, 1, 1}, amber{1, .72f, .33f, 1};
void style() {
    auto& s = ui::GetStyle();
    auto& c = s.Colors;
    c[ImGuiCol_WindowBg] = {.045f, .076f, .125f, .97f};
    c[ImGuiCol_TitleBg] = c[ImGuiCol_TitleBgActive] = {.075f, .22f, .40f, 1};
    c[ImGuiCol_MenuBarBg] = c[ImGuiCol_PopupBg] = {.055f, .1f, .165f, 1};
    c[ImGuiCol_Text] = {.88f, .92f, .98f, 1};
    c[ImGuiCol_TextDisabled] = {.58f, .67f, .8f, 1};
    c[ImGuiCol_Tab] = c[ImGuiCol_FrameBg] = c[ImGuiCol_Button] = {.105f, .173f, .257f, 1};
    c[ImGuiCol_TabSelected] = c[ImGuiCol_Header] = {.13f, .29f, .49f, 1};
    c[ImGuiCol_CheckMark] = c[ImGuiCol_SliderGrab] = c[ImGuiCol_TabSelectedOverline] = mint;
    s.FramePadding = {6, 3};
    s.ItemSpacing = {6, 5};
    s.WindowPadding = {10, 9};
    s.WindowRounding = 5;
}
void row(const char* label, double n, const char* unit = "ms") {
    ui::TextDisabled("%s", label);
    ui::SameLine(ui::GetWindowWidth() * .48f);
    ui::Text("%.2f %s", n, unit);
}
void section(const char* title) {
    ui::Spacing();
    ui::TextColored(ice, "%s", title);
    ui::Separator();
}
} // namespace
void Runtime::State::toggle(const char* label, Field field) {
    bool v = controls.get(field) != 0;
    if (ui::Checkbox(label, &v)) {
        send(field, v ? 1 : 0);
    }
}
void Runtime::State::levelDialog() {
    auto& dialog = level;
    auto choose = [&](const std::string& path) {
        if (path.size() >= sizeof dialog.path) {
            dialog.error = "The selected path is too long.";
            return;
        }
        std::memcpy(dialog.path, path.c_str(), path.size() + 1);
        dialog.error.clear();
    };
    if (dialog.open) {
        dialog.open = false;
        placement = Placement::None;
        choose(dialog.current);
        dialog.examples.clear();
        std::error_code error;
        const auto folder = assets / "levels" / "examples";
        for (std::filesystem::directory_iterator it(folder, error), end; !error && it != end;
             it.increment(error)) {
            if (it->path().extension() == ".json" && it->is_regular_file(error)) {
                const auto path = it->path().generic_u8string();
                dialog.examples.emplace_back(path.begin(), path.end());
            }
        }
        std::ranges::sort(dialog.examples);
        ui::OpenPopup("Load level");
    }
    ui::SetNextWindowSize({std::min(ui::GetIO().DisplaySize.x - 24, 560.f * context->scale()), 0});
    dialog.shown = ui::BeginPopupModal("Load level", nullptr, ImGuiWindowFlags_AlwaysAutoResize);
    if (!dialog.shown) {
        return;
    }
    if (auto path = dialog.picker.take()) {
        choose(*path);
    }
    if (auto error = dialog.picker.problem(); !error.empty()) {
        dialog.error = error;
    }
    const bool loading = !dialog.request.empty();
    ui::BeginDisabled(loading);
    ui::TextWrapped("Current level   %s", dialog.current.c_str());
    ui::SetNextItemWidth(-1);
    if (ui::BeginCombo("##examples", "Choose an example")) {
        for (const auto& path : dialog.examples) {
            const auto filename = path.find_last_of('/') + 1;
            if (ui::Selectable(path.c_str() + filename, path == dialog.path)) {
                choose(path);
            }
        }
        ui::EndCombo();
    }
    if (ui::IsWindowAppearing()) {
        ui::SetKeyboardFocusHere();
    }
    ui::SetNextItemWidth(-ui::CalcTextSize("Browse...").x - 24);
    const bool enter = ui::InputTextWithHint("##level", "Foundry level (.json)", dialog.path,
                                             sizeof dialog.path, ImGuiInputTextFlags_EnterReturnsTrue);
    ui::SameLine();
    if (ui::Button("Browse...")) {
        dialog.picker.open(window, "Foundry level", "json");
    }
    ui::TextWrapped("Loading starts a new session and clears previews, overrides and frame history.");
    if (!dialog.error.empty()) {
        ui::PushStyleColor(ImGuiCol_Text, amber);
        ui::TextWrapped("%s", dialog.error.c_str());
        ui::PopStyleColor();
    }
    ui::BeginDisabled(!dialog.path[0]);
    if ((ui::Button(loading ? "Loading..." : "Load") || enter) && dialog.path[0] && !loading) {
        try {
            dialog.request =
                std::filesystem::path(std::u8string(dialog.path, dialog.path + std::strlen(dialog.path)));
            dialog.error.clear();
        } catch (const std::exception& e) {
            dialog.error = e.what();
        }
    }
    ui::EndDisabled();
    ui::SameLine();
    if (ui::Button("Cancel") || (!loading && ui::IsKeyPressed(ImGuiKey_Escape))) {
        ui::CloseCurrentPopup();
        dialog.shown = false;
    }
    ui::EndDisabled();
    ui::EndPopup();
}
void Runtime::State::ui(const Scene& scene) {
    auto start = SDL_GetTicksNS();
    auto& v = scene.viewport;
    const auto scale = SDL_GetWindowDisplayScale(window);
    auto& io = ui::GetIO();
    if (dpi != scale) {
        if (!ini.empty()) {
            ui::SaveIniSettingsToDisk(ini.c_str());
        }
        dpi = scale;
        if (!(SDL_GetWindowFlags(window) & SDL_WINDOW_HIDDEN)) {
            if (auto* dir = SDL_GetPrefPath("Prkos", "ATLAS")) {
                ini = std::string(dir) + "layout-" + std::to_string(int(100 * scale)) + "-" +
                      std::to_string(v.windowWidth) + "x" + std::to_string(v.windowHeight) + ".ini";
                SDL_free(dir);
                io.IniFilename = ini.c_str();
                ui::LoadIniSettingsFromDisk(ini.c_str());
            }
        }
    }
    context->begin(float(v.pixelHeight) / float(v.windowHeight), scale);
    style();
    if (visible()) {
        debugDraw(scene);
    }
    auto& frames = recorder.live().frames;
    auto last = frames.count ? frames.last() : Frame{};
    const float w = io.DisplaySize.x, h = io.DisplaySize.y, top = ui::GetFrameHeight() + 7;
    bool compact = w < 1180 * context->scale();
    const float side = std::min(w - 16, std::max(315.f * context->scale(), w * .22f));
    const float bottomHeight = std::min(h * .43f, std::max(170.f * context->scale(), h * .23f));
    const float body = h - top - (bottom ? bottomHeight + 12 : 6);
    auto panel = [&](const char* title, bool* enabled, float x, float y, float width, float height) {
        auto when = layout ? ImGuiCond_Always : ImGuiCond_FirstUseEver;
        ui::SetNextWindowPos({x, y}, when);
        ui::SetNextWindowSize({width, height}, when);
        bool show = ui::Begin(title, enabled);
        auto size = ui::GetWindowSize();
        frame.coverage += size.x * size.y / std::max(1.f, w * h);
        return show;
    };
    if (visible() && ui::BeginMainMenuBar()) {
        ui::TextColored(mint, "ATLAS");
        ui::Separator();
        if (ui::BeginMenu("File")) {
            if (ui::MenuItem("Load level...", "Ctrl+O", false, !stress.saved)) {
                level.open = true;
            }
            ui::Separator();
            if (ui::MenuItem("Reset all overrides")) {
                send(F::ResetAll);
            }
            if (ui::MenuItem("Stop diagnostics", "F12")) {
                send(F::Shutdown);
            }
            ui::EndMenu();
        }
        if (ui::BeginMenu("Systems")) {
            ui::MenuItem("SOKRAT", nullptr, &left);
            ui::MenuItem("Aether", nullptr, &right);
            ui::MenuItem("Profiler", nullptr, &bottom);
            ui::MenuItem("RHIZOME", nullptr, &garden);
            ui::MenuItem("Engine metrics", nullptr, &systems);
            ui::EndMenu();
        }
        if (ui::BeginMenu("View")) {
            if (ui::MenuItem("HUD only")) {
                open(false);
                hud = true;
            }
            if (ui::MenuItem("Reset layout")) {
                layout = true;
                open(true);
            }
            ui::MenuItem("World inspector", nullptr, &inspectWorld);
            ui::MenuItem("Building coverage", nullptr, &mask);
            toggle("Free camera", F::Fly);
            toggle("Reference frustum", F::LockView);
            ui::EndMenu();
        }
        if (ui::BeginMenu("Capture")) {
            if (ui::MenuItem(recorder.armed ? "Disarm" : "Arm recorder")) {
                send(F::Record);
            }
            if (ui::MenuItem("Trigger marker")) {
                send(F::Mark);
            }
            float threshold = float(recorder.threshold);
            if (ui::SliderFloat("Trigger", &threshold, 1.1f, 2, "%.1fx target")) {
                recorder.threshold = threshold;
            }
            if (recorder.busy()) {
                ui::TextDisabled("Writing capture...");
            } else if (recorder.outcome()) {
                ui::Text("%s  %.1f ms", recorder.outcome() > 0 ? "Saved in atlas-captures" : "Write failed",
                         recorder.exportMs());
            }
            if (ui::MenuItem("Export history")) {
                send(F::Export);
            }
            ui::EndMenu();
        }
        if (ui::BeginMenu("Help")) {
            ui::TextUnformatted("F8  Toggle panels\nF12  Stop diagnostics\nClick timeline to inspect a "
                                "frame\nClick the scene to select an effect");
            ui::EndMenu();
        }
        ui::EndMainMenuBar();
    }
    if (level.open || level.shown) {
        levelDialog();
    }
    char gpuLabel[40] = "N/A";
    if (gpu && gpu->valid) {
        if (!gpuFrame) {
            std::snprintf(gpuLabel, sizeof gpuLabel, "pending");
        } else if (frame.key.frame - gpuFrame > 32) {
            std::snprintf(gpuLabel, sizeof gpuLabel, "stale");
        } else {
            std::snprintf(gpuLabel, sizeof gpuLabel, "%.2f", gpuMs);
        }
    }
    if (!visible() || w > 930) {
        ui::SetNextWindowPos({w - 8, 0}, ImGuiCond_Always, {1, 0});
        ui::SetNextWindowBgAlpha(.97f);
        ui::PushStyleVar(ImGuiStyleVar_WindowPadding, {8, 3});
        ui::Begin("##health", nullptr,
                  ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                      ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoInputs);
        if (hud || visible()) {
            if (last.interval > 0) {
                ui::TextColored(last.interval > target ? amber : mint, "%.0f FPS", 1000. / last.interval);
            } else {
                ui::TextDisabled("FPS ...");
            }
            ui::SameLine();
            ui::Text("CPU %.2f   GPU %s   Frame %.2f ms", last.ms, gpuLabel, last.interval);
        }
        if (overrides() || visible()) {
            if (hud || visible()) {
                ui::SameLine();
            }
            ui::TextColored(ice, "Overrides %d", overrides());
        }
#ifdef PRKOS_ATLAS_BRIDGE
        if (bridge) {
            ui::SameLine();
            ui::TextColored(amber, "LIVE");
        }
#endif
        if (previewing()) {
            ui::SameLine();
            ui::TextColored(mint, "FX %d", effects->stats.instances);
        }
        if (recorder.armed) {
            ui::SameLine();
            ui::TextColored(amber, recorder.triggered() ? "REC +2s" : "REC");
        }
        if (deepEnd) {
            ui::SameLine();
            ui::TextColored(amber, "DEEP");
        }
        ui::End();
        ui::PopStyleVar();
    }
    if (compact && (left || right)) {
        if (panel("Inspector", nullptr, 6, top, side, body)) {
            if (ui::BeginTabBar("modules")) {
                if (left && ui::BeginTabItem("SOKRAT", &left)) {
                    sokrat();
                    ui::EndTabItem();
                }
                if (right && ui::BeginTabItem("Aether", &right)) {
                    aether();
                    ui::EndTabItem();
                }
                ui::EndTabBar();
            }
        }
        ui::End();
    } else {
        if (left) {
            if (panel("SOKRAT", &left, 6, top, side, body)) {
                sokrat();
            }
            ui::End();
        }
        if (right) {
            if (panel("Aether", &right, w - side - 6, top, side, body)) {
                aether();
            }
            ui::End();
        }
    }
    if (bottom) {
        if (panel("Profiler", &bottom, 6, h - bottomHeight - 6, w - 12, bottomHeight)) {
            profiler();
        }
        ui::End();
    }
    if (garden && rhizome) {
        const float width = std::min(w - 16, 460.f * context->scale());
        const float x = w - 6 - width - (right && !compact ? side + 6 : 0);
        if (panel("RHIZOME: Surface Navigation", &garden, std::max(6.f, x), top + 24, width, body - 24)) {
            rhizome->lineWork = scene.draw.lines;
            rhizome->panel();
        }
        ui::End();
        rhizome->overlay(scene);
    }
    if (visible() && (inspectWorld || mask)) {
        inspector();
    }
    if (visible() && systems) {
        adapters();
    }
    layout = false;
    const auto submit = SDL_GetTicksNS();
    frame.ui = double(submit - start) * 1e-6;
    context->finish();
    frame.submit = double(SDL_GetTicksNS() - submit) * 1e-6;
    auto* data = ui::GetDrawData();
    frame.vertices = unsigned(data->TotalVtxCount);
    frame.indices = unsigned(data->TotalIdxCount);
    for (const auto* list : data->CmdLists) {
        frame.batches += unsigned(list->CmdBuffer.Size);
    }
    frame.upload = frame.vertices * sizeof(ImDrawVert) + frame.indices * sizeof(ImDrawIdx);
}
void Runtime::State::adapters() {
    ui::SetNextWindowSize({410, 540}, ImGuiCond_FirstUseEver);
    if (ui::Begin("Engine metrics", &systems)) {
        std::string_view owner;
        for (auto& d : metrics) {
            if (owner != d.owner) {
                owner = d.owner;
                section(d.owner);
            }
            if (!d.read) {
                ui::TextDisabled("%s   N/A", d.name);
                continue;
            }
            row(d.name, d.read(snapshot), d.unit);
            if (d.validity == Validity::Estimated && ui::IsItemHovered()) {
                ui::SetTooltip("Logical allocation estimate. Physical residency unknown.");
            }
        }
        section("ATLAS");
        row("Core and banks", double(sizeof(State) + 2 * sizeof(History)) / 1048576, "MiB");
        auto* fonts = ui::GetIO().Fonts;
        row("ImGui live", double(memory.bytes) / 1048576, "MiB");
        row("ImGui peak", double(memory.peak) / 1048576, "MiB");
        row("ImGui allocations", double(memory.calls), "calls");
        row("Font RGBA8", double(fonts->TexWidth * fonts->TexHeight) * 4 / 1048576, "MiB");
        row("Lost GPU", double(missing), "frames");
        row("Event wrap", double(recorder.live().events.lost), "events");
        ui::TextDisabled("Backend allocation / UMA residency N/A");
    }
    ui::End();
}
void Runtime::State::settings() {
    section("Simulation");
    toggle("Pause", F::Pause);
    ui::SameLine();
    ui::BeginDisabled(!controls.get(F::Pause));
    if (ui::Button("Step  1/120 s")) {
        send(F::Step);
    }
    ui::EndDisabled();
    float t = float(controls.get(F::Scale));
    ui::SetNextItemWidth(-66);
    if (ui::SliderFloat("Speed", &t, .05f, 2, "%.2fx")) {
        send(F::Scale, t);
    }
    toggle("Free camera", F::Fly);
    if (ui::Button("Reset world controls")) {
        send(F::ResetModule, 0, int(Module::World));
    }
}
void Runtime::State::sokrat() {
    const auto& d = snapshot.draw;
    const auto& terrain = snapshot.terrain;
    if (!ui::BeginTabBar("policy", ImGuiTabBarFlags_FittingPolicyScroll)) {
        return;
    }
    if (ui::BeginTabItem("Overview")) {
        section("Frame time  /  CPU work");
        ui::TextColored(mint, "%.2f ms target   |   %d x %d", target, snapshot.viewport.pixelWidth,
                        snapshot.viewport.pixelHeight);
        ui::TextDisabled("Last %zu frames   /   age %.0f ms",
                         std::min<size_t>(240, recorder.live().frames.count),
                         double(SDL_GetTicksNS() - snapshotNs) * 1e-6);
        row("Median", p50);
        row("p95", p95);
        row("p99", p99);
        if (gpuFrame) {
            ui::Text("GPU %.2f ms   F%llu", gpuMs, static_cast<unsigned long long>(gpuFrame));
        } else {
            ui::TextDisabled("GPU timestamps unavailable or pending");
        }
        section("World");
        ui::Text("Rock %s   /   Shadows %s", paint::detailName(snapshot.rock),
                 paint::detailName(snapshot.shadow));
        ui::Text("Tiles %zu   /   %zu pending", terrain.visible, terrain.missing);
        ui::Text("%zu draws   /   %zu triangles", d.draws, d.vertices / 3);
        ui::Text("Models %zu   /   Lamps + sun %zu draws", d.models, d.shadowDraws);
        row("Terrain cache", double(terrain.textureBytes) / 1048576, "MiB");
        row("Targets", double(d.targetBytes) / 1048576, "MiB");
        settings();
        ui::EndTabItem();
    }
    if (ui::BeginTabItem("Culling")) {
        section("Opaque buildings  /  colour pass");
        const auto& o = d.occlusion;
        int choice = int(controls.get(F::Occlusion));
        ui::SetNextItemWidth(-1);
        if (ui::Combo("##mode", &choice, "AUTO\0FORCE ON\0FORCE OFF\0")) {
            send(F::Occlusion, choice);
        }
        const char* modes[] = {"Off", "Observe", "On", "Adaptive"};
        ui::Checkbox("Coverage grid", &mask);
        ui::Text("Effective %s   /   %d columns", modes[int(snapshot.occlusion)], snapshot.grid);
        ui::Text("Near-view test  %s", snapshot.nearBuildings ? "on" : "off");
        ui::Text("Candidates %zu   /   hidden %zu", o.candidates, o.hidden);
        ui::Text("Cell tests %zu   /   cache hits %zu", o.cellTests, o.hits);
        ui::Text("Fallbacks %zu", o.overflow);
        row("CPU mask", o.cpuMs);
        row("Peak", double(o.peakBytes) / 1024, "KiB");
        ui::Text("Triangles %zu of %zu", d.buildings.picture, d.buildings.all);
        section("Independent shadow pass");
        ui::Text("Depth triangles %zu", d.buildings.depth);
        ui::Text("Refresh  %s", paint::causeName(d.shadows.cause));
        ui::TextWrapped("Unknown or incomplete coverage keeps geometry visible. Frustum and shadow passes "
                        "stay independent.");
        ui::EndTabItem();
    }
    if (ui::BeginTabItem("Budgets")) {
        section("Quality governor");
        toggle("Hold quality", F::Hold);
        ui::Text("Policy  %s", controls.get(F::Hold) ? "held"
                               : snapshot.adaptive   ? "AUTO"
                                                     : "fixed by launch options");
        ui::TextWrapped("Input is frame work including UI and presentation, before the limiter. Changes "
                        "apply next frame.");
        ui::Text("Terrain  %.1f / %d MiB", double(terrain.textureBytes) / 1048576, snapshot.memoryMiB);
        ui::Text("Coarser by %zu levels", terrain.coarser);
        section("Aether  /  group");
        int budget = int(controls.get(F::Budget));
        ui::SetNextItemWidth(-1);
        if (ui::SliderInt("##budget", &budget, 0, 128, "%d births / tick")) {
            send(F::Budget, budget);
        }
        ui::TextDisabled("Priority zero is protected.");
        if (effects && effects->current()) {
            auto& e = effects->current()->latest;
            ui::Text("Last request %d   granted %d", e.demand, e.granted);
            ui::Text("Born %d   capacity loss %d", e.born, e.capacity);
        }
        if (ui::Button("Reset budget")) {
            send(F::ResetField, 0, int(F::Budget));
        }
        if (ui::Button("Reset SOKRAT")) {
            send(F::ResetModule, 0, int(Module::Sokrat));
        }
        ui::EndTabItem();
    }
    if (ui::BeginTabItem("Decisions")) {
        trace();
        section("Quality transitions");
        if (!changes.count) {
            ui::TextDisabled("No quality change in this run.");
        }
        for (size_t i = changes.count; i > 0; --i) {
            auto& e = changes[i - 1];
            auto& q = e.quality;
            ui::Text("F%llu -> F%llu  %s", static_cast<unsigned long long>(e.frame),
                     static_cast<unsigned long long>(e.frame + 1),
                     q.setting == 3   ? "Aether"
                     : q.setting == 2 ? "Smoke"
                     : q.setting      ? "Rock"
                                      : "Shadows");
            ui::Text("Step %d to %d   %s   p95 %.2f ms", q.from, q.to, prkos::sokrat::reasonName(q.reason),
                     q.beforeMs);
        }
        ui::EndTabItem();
    }
    ui::EndTabBar();
}
void Runtime::State::chart() {
    if (frozen && !heldChart) {
        frozenFrames = recorder.live().frames;
    }
    heldChart = frozen;
    auto& frames = frozen ? frozenFrames : recorder.live().frames;
    auto p = ui::GetCursorScreenPos();
    ImVec2 size{std::max(1.f, ui::GetContentRegionAvail().x),
                std::max(40.f, ui::GetContentRegionAvail().y - 5)};
    ui::InvisibleButton("history", size);
    auto* draw = ui::GetWindowDrawList();
    draw->AddRectFilled(p, {p.x + size.x, p.y + size.y}, IM_COL32(9, 17, 29, 255), 4);
    if (!frames.count) {
        return;
    }
    const size_t count = std::min<size_t>(frames.count, 1200), offset = frames.count - count;
    const double ceiling = chartCeiling(frames, count, target);
    // Reserve a margin so neither the peak nor a slow frame can obscure the scale labels.
    char ref[52], range[52];
    std::snprintf(ref, sizeof ref, "%.2f ms target", target);
    std::snprintf(range, sizeof range, "0 - %.1f ms", ceiling);
    const float gutter = std::max(ui::CalcTextSize(ref).x, ui::CalcTextSize(range).x) + 16;
    const bool labels = size.x > gutter * 2;
    if (labels) {
        p.x += gutter;
        size.x -= gutter;
    }
    // Group thin samples into finite columns. Each rectangle retains the whole CPU range.
    const int columns = std::min({int(count), int(size.x), 320});
    const float width = size.x / float(columns);
    auto y = [&](double v) {
        const double fraction = std::isfinite(v) ? std::clamp(v / ceiling, 0., 1.) : 0.;
        return p.y + size.y - 1 - float(fraction) * (size.y - 2);
    };

    if (labels) {
        const float font = ui::GetFontSize();
        const float labelY = std::clamp(y(target) - font * .5f, p.y, p.y + std::max(0.f, size.y - font));
        if (labelY >= p.y + font + 3) {
            draw->AddText({p.x - gutter + 8, p.y + 2}, IM_COL32(152, 180, 214, 255), range);
        }
        draw->AddText({p.x - gutter + 8, labelY}, IM_COL32(250, 193, 113, 255), ref);
    }
    draw->PushClipRect(p, {p.x + size.x, p.y + size.y}, true);
    for (int col = 0; col < columns; ++col) {
        double lo = 1e9, hi = 0, gpuMax = 0;
        for (size_t i = size_t(col) * count / size_t(columns); i < size_t(col + 1) * count / size_t(columns);
             ++i) {
            auto& sample = frames[offset + i];
            if (sample.gpuState == Validity::Measured) {
                gpuMax = std::max(gpuMax, sample.gpu);
            }
            auto ms = sample.ms;
            lo = std::min(lo, ms);
            hi = std::max(hi, ms);
        }
        float x = p.x + float(col) * width;
        draw->AddRectFilled({x, std::max(p.y, y(hi) - 2)}, {x + width, y(lo)},
                            hi > target ? IM_COL32(255, 144, 75, 255) : IM_COL32(70, 219, 207, 255));
        if (gpuMax > 0) {
            draw->AddRectFilled({x, std::max(p.y, y(gpuMax) - 1)}, {x + width * .65f, y(gpuMax) + 1},
                                IM_COL32(116, 164, 255, 255));
        }
    }
    draw->AddLine({p.x, y(target)}, {p.x + size.x, y(target)}, IM_COL32(226, 168, 91, 170));
    draw->PopClipRect();
    if (ui::IsItemHovered() && ui::GetMousePos().x >= p.x) {
        auto i =
            std::min(count - 1, size_t(std::max(0.f, (ui::GetMousePos().x - p.x) / size.x) * float(count)));
        const auto& f = frames[offset + i];
        ui::BeginTooltip();
        ui::Text("Frame %llu   tick %llu   CPU %.3f ms", static_cast<unsigned long long>(f.key.frame),
                 static_cast<unsigned long long>(f.key.tick), f.ms);
        if (f.gpuState == Validity::Measured) {
            ui::Text("GPU %.3f ms", f.gpu);
        }
        ui::EndTooltip();
        if (ui::IsItemClicked()) {
            selected = f;
            frozen = true;
        }
    }
}
void Runtime::State::profiler() {
    if (ui::Button(frozen ? "Live" : "Freeze")) {
        frozen = !frozen;
        if (frozen && recorder.live().frames.count) {
            selected = recorder.live().frames.last();
        } else {
            selected.reset();
        }
    }
    ui::SameLine();
    if (ui::Button(recorder.armed ? "Disarm" : "Record")) {
        send(F::Record);
    }
    ui::SameLine();
    ui::SetNextItemWidth(std::min(240.f, ui::GetWindowWidth() * .32f));
    if (ui::InputTextWithHint("##console", "Console   e.g. budget 4", console, sizeof console,
                              ImGuiInputTextFlags_EnterReturnsTrue)) {
        char name[32]{}, extra{};
        double number = 0;
        int args = std::sscanf(console, "%31s %lf %c", name, &number, &extra);
        message = "Unknown command";
        for (auto& d : fields()) {
            if (d.name == name && args == (d.kind == Kind::Action ? 1 : 2)) {
                send(d.id, number);
                break;
            }
        }
        console[0] = 0;
    }
    ui::SameLine();
    ui::TextColored(ice, "%s", message);
    if (recorder.live().frames.count) {
        const auto& f = selected ? *selected : recorder.live().frames.last();
        ui::Text("F%llu   CPU %.2f ms   Sim %.2f   Tiles %.2f   Render %.2f   Present %.2f   UI %.3f + %.3f",
                 static_cast<unsigned long long>(f.key.frame), f.ms, f.simulation, f.prepare, f.render,
                 f.present, f.ui, f.submit);
        if (f.gpuState == Validity::Measured) {
            ui::SameLine();
            ui::Text("GPU %.3f ms", f.gpu);
        }
        ui::TextDisabled("ATLAS  %u vertices   %u indices   %u commands   %.1f KiB geometry   %.0f%% panels  "
                         " %.2f s history",
                         f.vertices, f.indices, f.batches, double(f.upload) / 1024, 100. * f.coverage,
                         recorder.live().seconds());
    }
    chart();
}
} // namespace atlas
