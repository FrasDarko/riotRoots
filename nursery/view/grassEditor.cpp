#include "view/grassEditor.hpp"
#include "prkos/geometry/perspective.hpp"
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>
#include <imgui.h>
#include <misc/cpp/imgui_stdlib.h>

namespace nursery {
namespace {
namespace g = prkos::grass;
constexpr ImVec4 mint{.69f, .90f, .59f, 1}, warning{.99f, .76f, .37f, 1};
void heading(const char* label) {
    ImGui::Spacing();
    ImGui::TextColored(mint, "%s", label);
    ImGui::Separator();
}
std::string title(std::string_view key) {
    std::string result;
    for (char c : key) {
        if (c >= 'A' && c <= 'Z') {
            result += ' ';
            result += char(c + 32);
        } else {
            result += result.empty() ? char(c - 32) : c;
        }
    }
    return result;
}
// Prefer the editable source when launched from the project root.
std::filesystem::path preset(const std::filesystem::path& staged, const std::string& id) {
    auto name = std::filesystem::path("vegetation") / (id + ".grass.json");
    auto authored = "assets" / name;
    return std::filesystem::exists(authored) ? authored : staged / name;
}
} // namespace
void GrassEditor::setup(SDL_GPUDevice* gpu, SDL_Renderer* compositor, const std::filesystem::path& root) {
    device = gpu;
    screen = compositor;
    assets = root;
    auto& p = preview.patch;
    p.surface.line = {{0, .16}, {3, -.13}, {5, -.17}, {8.5, .14}};
    p.surface.halfSpan = prkos::walkFrontM;
    p.surface.measure();
    auto& bed = current.bed;
    bed.id = "preview";
    bed.right = 8.5;
    for (auto pos : {g::Point{1.7, .6}, g::Point{3.1, .84}, g::Point{4.55, .61}, g::Point{7.1, .86}}) {
        auto brush = g::Brush{};
        brush.brushSeed += unsigned(bed.strokes.size());
        bed.strokes.push_back(g::stamp(unsigned(bed.strokes.size() + 1), brush, pos.s, pos.d));
    }
}
void GrassEditor::open(const std::filesystem::path& path) {
    auto atlas = std::make_shared<g::Atlas>();
    auto style = g::load(path, atlas.get());
    preview.atlas = std::move(atlas);
    obsolete = baking.valid();
    atlasReady = true;
    current.style = style;
    source = path;
    destination = path.string();
    committed = reference = current;
    compare = false;
    past.clear();
    future.clear();
    meshDirty = true;
    atlasDirty = false;
    notice = "Loaded " + style.id;
}
void GrassEditor::refresh() {
    const auto& doc = compare ? reference : current;
    auto& patch = preview.patch;
    meshDirty |= patch.style.repeatLength != doc.style.repeatLength;
    patch.style = doc.style;
    if (device && !renderer) {
        renderer = std::make_unique<prkos::paint::GrassRenderer>(device, screen, assets);
    }
    bool editing = ImGui::IsMouseDown(0);
    bool mesh = meshDirty && (!editing || ImGui::GetTime() - lastBuild >= .1 || !patch.mask.revision);
    // Continue displaying the previous atlas while the worker bakes the
    // latest edit. A reload or another edit supersedes any pending result.
    if (baking.valid()) {
        obsolete |= atlasDirty;
        if (baking.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
            auto pixels = baking.get();
            if (!obsolete) {
                preview.atlas = std::make_shared<g::Atlas>(std::move(pixels));
                atlasReady = true;
            }
        }
    }
    if (atlasDirty && !editing && !baking.valid()) {
        obsolete = false;
        baking = std::async(std::launch::async, [style = doc.style] { return g::bake(style); });
        atlasDirty = false;
    }
    if (mesh) {
        patch.bed = doc.bed;
        patch.rebuild();
        meshDirty = false;
        lastBuild = ImGui::GetTime();
        cells = 0;
        for (auto& [key, page] : patch.mask.pages) {
            for (auto hit : page.bits) {
                cells += std::popcount(hit) >= 8;
            }
        }
    }
    if (renderer && (mesh || atlasReady)) {
        if (renderer->stats().bytes == 0) {
            renderer->upload({&preview, 1});
        } else {
            renderer->update(0, preview, mesh, atlasReady);
        }
        atlasReady = false;
    }
}
void GrassEditor::history(bool redo) {
    auto& from = redo ? future : past;
    if (from.empty()) {
        return;
    }
    (redo ? past : future).push_back(committed);
    auto& next = from.back();
    auto& a = current.style;
    auto& b = next.style;
    meshDirty |= compare || current.bed != next.bed || a.seed != b.seed || a.accentsPerM != b.accentsPerM;
    atlasDirty |= compare || a.seed != b.seed || a.bladesPerRepeat != b.bladesPerRepeat;
    for (auto f : g::parameters()) {
        if (a.*f.field != b.*f.field) {
            meshDirty |= f.cost == 'M';
            atlasDirty |= f.cost == 'A';
        }
    }
    current = committed = std::move(next);
    from.pop_back();
    compare = false;
    plan.selected = -1;
}
void GrassEditor::sidebar() {
    heading("GRASS PATCH");
    for (auto& [name, key] : {std::pair{"Moss cushion", "moss"}, std::pair{"Ochre meadow", "meadow"},
                              std::pair{"Wild tuft", "wild"}}) {
        if (ImGui::Selectable(name, current.style.id == key, 0, {0, 26})) {
            open(preset(assets, key));
        }
    }
    ImGui::Spacing();
    bool create = ImGui::Button("New");
    ImGui::SameLine();
    if (ImGui::Button("Duplicate") || create) {
        if (create) {
            current.style = {};
        }
        do {
            current.style.id = "patch-" + std::to_string(++serial);
            source = current.style.id + ".grass.json";
        } while (std::filesystem::exists(source));
        destination = source.string();
        committed = reference = current;
        compare = false;
        past.clear();
        future.clear();
        notice = "New profile " + current.style.id;
        meshDirty = atlasDirty = true;
    }
    ImGui::BeginDisabled(past.empty());
    if (ImGui::Button("Undo")) {
        history(false);
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(future.empty());
    if (ImGui::Button("Redo")) {
        history(true);
    }
    ImGui::EndDisabled();
    if (ImGui::Button("Restore defaults")) {
        auto id = current.style.id;
        current.style = {};
        current.style.id = id;
        meshDirty = atlasDirty = true;
    }
    heading("RESOURCE");
    ImGui::SetNextItemWidth(-1);
    ImGui::InputText("##file", &destination);
    if (ImGui::Button("Open")) {
        open(destination);
    }
    ImGui::SameLine();
    if (ImGui::Button("Reload")) {
        open(source);
    }
    if (ImGui::Button("Save")) {
        g::save(current.style, source);
        reference = current;
        notice = "Saved " + source.filename().string();
    }
    ImGui::SameLine();
    if (ImGui::Button("Export")) {
        g::save(current.style, destination);
        notice = "Exported " + current.style.id;
    }
    ImGui::TextWrapped("%s", notice.c_str());
    heading("DISPLAY");
    if (ImGui::Checkbox("Before", &compare)) {
        meshDirty = atlasDirty = true;
        frozen = true;
    }
    if (ImGui::Button("Set reference")) {
        reference = current;
        frozen = true;
        compare = false;
        meshDirty = atlasDirty = true;
    }
    ImGui::Checkbox("Mask", &view.mask);
    ImGui::Checkbox("Distance", &view.distance);
    ImGui::Checkbox("Base", &view.base);
    ImGui::Checkbox("Strips", &view.strips);
    ImGui::Checkbox("Wireframe", &view.wire);
    ImGui::Checkbox("Page seams", &view.seams);
    ImGui::Checkbox("Depth", &view.depth);
    ImGui::Checkbox("Wind", &view.wind);
    ImGui::Checkbox("Freeze time", &frozen);
    int choice = view.forced + 1;
    ImGui::SetNextItemWidth(-1);
    if (ImGui::Combo("##lod", &choice,
                     "Auto LOD\0LOD 0  /  Near\0LOD 1  /  Play\0LOD 2  /  Far\0LOD 3  /  Base\0")) {
        view.forced = choice - 1;
    }
    ImGui::SetNextItemWidth(-1);
    ImGui::SliderFloat("##zoom", &zoom, .65f, 3.f, "Zoom %.2f x", ImGuiSliderFlags_AlwaysClamp);
}
void GrassEditor::properties(bool ground) {
    auto& s = current.style;
    g::Style defaults;
    auto reset = [&](auto& value, auto initial) {
        ImGui::SameLine();
        if (ImGui::SmallButton("R")) {
            value = initial;
            return true;
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("Restore default");
        }
        return false;
    };
    auto integer = [&](const char* label, int& value, int lo, int hi, int initial) {
        ImGui::PushID(label);
        ImGui::TextUnformatted(label);
        ImGui::SameLine(145);
        ImGui::SetNextItemWidth(-32);
        bool edit = ImGui::SliderInt("##value", &value, lo, hi, "%d", ImGuiSliderFlags_AlwaysClamp);
        edit |= reset(value, initial);
        ImGui::PopID();
        return edit;
    };
    auto seed = [&](const char* label, unsigned& value, unsigned initial) {
        ImGui::PushID(label);
        ImGui::TextUnformatted(label);
        ImGui::SameLine(145);
        ImGui::SetNextItemWidth(-32);
        bool edit = ImGui::InputScalar("##seed", ImGuiDataType_U32, &value);
        edit |= reset(value, initial);
        ImGui::PopID();
        return edit;
    };
    if (ground) {
        ImGui::Checkbox("Show tall grass", &view.strips);
        ImGui::TextDisabled("Turf mix blends dry litter and green fans.");
    } else {
        heading("FUTURE BRUSH");
        ImGui::TextDisabled("Reshape changes the selected stroke.");
        integer("Lobes", s.lobes, 2, 9, defaults.lobes);
        seed("Brush seed", s.brushSeed, defaults.brushSeed);
    }
    char prior = 'K';
    for (auto f : g::parameters()) {
        if (ground != (f.cost == 'G')) {
            continue;
        }
        if (f.cost != prior) {
            prior = f.cost;
            if (prior == 'M') {
                heading("SILHOUETTE");
                ImGui::Checkbox("Lock seed", &locked);
                ImGui::SameLine();
                ImGui::BeginDisabled(locked);
                bool changed = ImGui::Button("New style seed");
                if (changed) {
                    ++s.seed;
                }
                changed |= seed("Style seed", s.seed, defaults.seed);
                ImGui::EndDisabled();
                if (changed) {
                    meshDirty = atlasDirty = true;
                }
                meshDirty |= integer("Accents / m", s.accentsPerM, 0, 3, defaults.accentsPerM);
            }
            if (prior == 'A') {
                heading("BLADE ATLAS");
                atlasDirty |= integer("Blades / repeat", s.bladesPerRepeat, 8, 160, defaults.bladesPerRepeat);
            }
            if (prior == 'U') {
                heading("MATERIAL & WIND");
            }
            if (prior == 'G') {
                heading("GROUND MATERIAL");
            }
        }
        if (f.field == &g::Style::groundFade) {
            heading("EDGE & DETAIL");
        }
        ImGui::PushID(f.key);
        ImGui::TextUnformatted(title(f.key).c_str());
        ImGui::SameLine(145);
        ImGui::SetNextItemWidth(-32);
        auto& value = s.*f.field;
        auto format = std::string("%.3f ") + f.unit;
        bool edit = ImGui::SliderScalar("##value", ImGuiDataType_Double, &value, &f.low, &f.high,
                                        format.c_str(), ImGuiSliderFlags_AlwaysClamp);
        edit |= reset(value, defaults.*f.field);
        if (edit) {
            if (!std::isfinite(value)) {
                value = defaults.*f.field;
            }
            meshDirty |= prior == 'M';
            atlasDirty |= prior == 'A';
        }
        ImGui::PopID();
    }
    heading("PALETTE");
    for (auto [label, field] :
         {std::pair{"Soil", &g::Style::soilColor}, std::pair{"Moss", &g::Style::mossColor},
          std::pair{"Root", &g::Style::rootColor}, std::pair{"Middle", &g::Style::midColor},
          std::pair{"Tip", &g::Style::tipColor}}) {
        if (ground != (field == &g::Style::soilColor || field == &g::Style::mossColor)) {
            continue;
        }
        auto& c = s.*field;
        float rgb[] = {float(c >> 16) / 255, float((c >> 8) & 255) / 255, float(c & 255) / 255};
        ImGui::PushID(label);
        ImGui::TextUnformatted(label);
        ImGui::SameLine(90);
        ImGui::SetNextItemWidth(-32);
        if (ImGui::ColorEdit3("##rgb", rgb, ImGuiColorEditFlags_DisplayHex)) {
            c = 0;
            for (auto v : rgb) {
                c = (c << 8) | unsigned(std::round(255 * std::clamp(v, 0.f, 1.f)));
            }
        }
        reset(c, defaults.*field);
        ImGui::PopID();
    }
}
void GrassEditor::scene(float width, float height) {
    auto* list = ImGui::GetWindowDrawList();
    auto a = ImGui::GetCursorScreenPos();
    ImVec2 z{a.x + width, a.y + height};
    list->PushClipRect(a, z, true);
    auto& p = preview.patch;
    view.width = int(width);
    view.height = int(height);
    view.x = 4.25;
    view.y = -.63;
    view.scale = width / 9 * zoom;
    auto at = [&](double x, double y) {
        return ImVec2{a.x + width * .5f + float((x - view.x) * view.scale),
                      a.y + height * .5f + float((y - view.y) * view.scale)};
    };
    list->AddRectFilledMultiColor(a, z, IM_COL32(50, 84, 105, 255), IM_COL32(50, 84, 105, 255),
                                  IM_COL32(224, 205, 156, 255), IM_COL32(224, 205, 156, 255));
    for (size_t i = 1; i < p.surface.line.size(); ++i) {
        auto left = p.surface.line[i - 1], right = p.surface.line[i];
        auto fill = [&](double top, double bottom, ImU32 color) {
            list->AddQuadFilled(at(left.x, left.y + top), at(right.x, right.y + top),
                                at(right.x, right.y + bottom), at(left.x, left.y + bottom), color);
        };
        fill(-p.surface.halfSpan, p.surface.halfSpan, IM_COL32(233, 190, 115, 255));
        fill(p.surface.halfSpan, 1.05, IM_COL32(178, 125, 69, 255));
        fill(1.05, 6, IM_COL32(119, 80, 54, 255));
    }
    auto layer = [&](bool front) {
        if (renderer) {
            auto* image = renderer->draw({&preview, 1}, view, front);
            if (image) {
                list->AddImage(ImTextureID(image), a, z);
            }
        }
    };
    layer(false);
    // A metre reference standing exactly on the character plane.
    double x = 3.45;
    auto ground = p.surface.project(p.surface.arcAt(x), .75, 1.5);
    auto point = [&](double u, double h) { return at(x + u, ground.y - h); };
    auto ink = IM_COL32(28, 52, 55, 255);
    auto limb = [&](double u, double h, double v, double k, double w) {
        list->AddLine(point(u, h), point(v, k), ink, float(view.scale * w));
    };
    for (int dir : {-1, 1}) {
        limb(dir * .08, .92, dir * .14, .48, .145);
        limb(dir * .14, .53, dir * .13, .055, .105);
        limb(dir * .13 - .05, .045, dir * .13 + .11, .045, .09);
        limb(dir * .15, 1.39, dir * .225, 1.11, .082);
        limb(dir * .225, 1.13, dir * .195, .87, .073);
        list->AddCircleFilled(point(dir * .195, .88), float(.048 * view.scale), ink);
    }
    list->AddQuadFilled(point(-.185, 1.44), point(.185, 1.44), point(.13, .86), point(-.13, .86), ink);
    limb(0, 1.36, 0, 1.59, .12);
    list->AddCircleFilled(point(0, 1.62), float(.13 * view.scale), ink);
    layer(true);
    list->AddText(point(.36, 1.73), IM_COL32_WHITE, "1.75 m");
    list->AddText({a.x + 12, a.y + 10}, IM_COL32_WHITE,
                  renderer ? "GAME VIEW    /    10 deg" : "No Vulkan device   /   Plan editing available");
    list->PopClipRect();
    ImGui::Dummy({width, height});
}
void GrassEditor::draw() {
    if (source.empty()) {
        open(preset(assets, "meadow"));
    }
    if (!frozen) {
        view.seconds += ImGui::GetIO().DeltaTime;
    }
    if (ImGui::GetIO().KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_Z)) {
        history(ImGui::GetIO().KeyShift);
    }
    if (ImGui::GetIO().KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_Y)) {
        history(true);
    }
    auto size = ImGui::GetContentRegionAvail();
    float h = size.y - 60;
    ImGui::BeginChild("profiles", {202, h}, ImGuiChildFlags_Borders);
    try {
        sidebar();
    } catch (const std::exception& e) {
        notice = e.what();
    }
    ImGui::EndChild();
    ImGui::SameLine();
    ImGui::BeginChild("patchView", {size.x - 580, h});
    refresh();
    float width = ImGui::GetContentRegionAvail().x - 6;
    bool small = width < 570 || h < 650;
    if (small) {
        ImGui::Checkbox("Plan view", &showPlan);
    }
    if (!small || !showPlan) {
        scene(width, small ? h - 50 : h - 335);
    }
    if (!small || showPlan) {
        heading("PLAN    /    LOCAL METRES");
        plan.seams = view.seams;
        plan.distance = view.distance;
        ImGui::BeginDisabled(compare);
        auto& p = preview.patch;
        if (!compare) {
            p.bed = current.bed;
        }
        if (plan.draw(p, current.style, width, 143)) {
            current.bed = p.bed;
            meshDirty = true;
        }
        ImGui::EndDisabled();
    }
    ImGui::EndChild();
    ImGui::SameLine();
    ImGui::BeginChild("settings", {0, h}, ImGuiChildFlags_Borders);
    ImGui::BeginDisabled(compare);
    if (ImGui::BeginTabBar("Patch style")) {
        if (ImGui::BeginTabItem("Ground Cover")) {
            properties(true);
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Grass")) {
            properties(false);
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
    ImGui::EndDisabled();
    ImGui::EndChild();
    if (!ImGui::IsAnyItemActive() && !plan.dragging && current != committed) {
        past.push_back(committed);
        committed = current;
        future.clear();
    }
    auto stats = renderer ? renderer->stats() : prkos::paint::GrassStats{};
    ImGui::Separator();
    ImGui::TextColored(
        mint,
        "%d cells    /    %zu spans    /    %zu triangles    /    %zu draws    /    %d x %d x %d "
        "RGBA8    /    LOD %d    /    mesh %llu%s",
        cells, stats.spans, stats.triangles, stats.draws, g::atlasWidth, g::atlasHeight, g::atlasLayers,
        stats.lod, static_cast<unsigned long long>(preview.patch.mask.revision),
        baking.valid() ? "    /    Baking..." : "");
    if (stats.omitted) {
        ImGui::TextColored(warning, "%zu spans limited to base", stats.omitted);
    } else if (current.style.width < 2 * current.style.edgeWidth) {
        ImGui::TextColored(warning, "Width below twice the edge transition");
    } else if (current.style.bladeWidth * view.scale < 1) {
        ImGui::TextColored(warning, "Subpixel blade width at this zoom");
    } else {
        ImGui::TextDisabled("Submission counters    /    GPU timestamps unavailable");
    }
}
} // namespace nursery
