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
    solo = -1;
    if (style.profile && !current.style.profile) {
        legacyPreview = current.bed;
        current.bed.strokes.clear();
    } else if (!style.profile && current.style.profile && legacyPreview)
        current.bed = *legacyPreview;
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
    if (patch.style.profile && solo >= 0 && !compare) {
        auto& layers = patch.style.profile->enabled;
        for (int i = 0; i < 6; ++i)
            layers[i] = (i == solo);
    }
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
        if (patch.style.profile) {
            patch.bed.region = patch.style.profile->defaults;
        } else {
            patch.bed.region.reset();
        }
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
    meshDirty |= compare || current.bed != next.bed || a.profile != b.profile || a.seed != b.seed ||
                 a.accentsPerM != b.accentsPerM;
    atlasDirty |=
        compare || a.profile != b.profile || a.seed != b.seed || a.bladesPerRepeat != b.bladesPerRepeat;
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
                              std::pair{"Wild tuft", "wild"}, std::pair{"Meadow / Pitoma", "pitoma"},
                              std::pair{"Meadow / Bujna", "bujna"}, std::pair{"Meadow / Divlja", "divlja"}}) {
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
        current.style = current.style.profile ? g::preset(id == "pitoma"   ? 0
                                                          : id == "divlja" ? 2
                                                                           : 1)
                                              : g::Style{};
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
    ImGui::Checkbox("Overdraw", &view.overdraw);
    ImGui::Checkbox("Crawler", &crawler);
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
    g::Style defaults = s.profile ? g::preset(s.id == "pitoma" ? 0 : s.id == "divlja" ? 2 : 1) : g::Style{};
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
        if (s.profile && f.field == &g::Style::height)
            continue;
        if (s.profile && f.field == &g::Style::bladeWidth)
            f.low = .005;
        if (s.profile && (f.field == &g::Style::length || f.field == &g::Style::width))
            f.high = 8;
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
void GrassEditor::meadowSettings() {
    auto& s = current.style;
    auto& m = *s.profile;
    auto& r = m.defaults;
    const auto base = g::preset(s.id == "pitoma" ? 0 : s.id == "divlja" ? 2 : 1);
    auto& b = *base.profile;
    if (!ImGui::BeginTabBar("Meadow", ImGuiTabBarFlags_FittingPolicyScroll))
        return;
    static constexpr const char* names[] = {"Ground",   "Short grass", "Edge",     "Tall grass",
                                            "Rosettes", "Flowers",     "Material", "Wind"};
    for (int i = 0; i < 8; ++i) {
        if (!ImGui::BeginTabItem(names[i]))
            continue;
        ImGui::PushID(i);
        meshDirty |= ImGui::Checkbox("Enabled", &m.enabled[i]);
        if (i < 6) {
            ImGui::SameLine();
            bool only = solo == i;
            if (ImGui::Checkbox("Solo", &only)) {
                solo = only ? i : -1;
                meshDirty = true;
            }
        }
        ImGui::SameLine();
        bool reset = ImGui::Button("Reset");
        if (reset) {
            m.enabled[i] = true;
            meshDirty = true;
        }
        auto slider = [&](const char* key, double& v, double initial, double lo, double hi) {
            if (reset)
                v = initial;
            ImGui::SetNextItemWidth(154);
            return ImGui::SliderScalar(key, ImGuiDataType_Double, &v, &lo, &hi, "%.3f",
                                       ImGuiSliderFlags_AlwaysClamp);
        };
        auto ratio = [&](const char* label, double g::MeadowRegion::* field, double lo = 0, double hi = 1) {
            meshDirty |= slider(label, r.*field, b.defaults.*field, lo, hi);
        };
        using R = g::MeadowRegion;
        switch (i) {
        case g::Ground:
            ratio("Coverage", &R::ground);
            if (reset) {
                for (auto f : g::parameters())
                    if (f.cost == 'G')
                        s.*f.field = base.*f.field;
                s.mossColor = base.mossColor;
                s.soilColor = base.soilColor;
            }
            properties(true);
            break;
        case g::Short:
            ratio("Coverage", &R::shortGrass);
            break;
        case g::Edge:
            ratio("Coverage", &R::edge);
            ratio("Overhang (m)", &R::overhang, .05, .30);
            ratio("Irregularity", &R::irregularity);
            break;
        case g::Tall: {
            if (reset) {
                for (auto f : g::parameters())
                    if (f.cost == 'M' || f.cost == 'A')
                        s.*f.field = base.*f.field;
                s.bladesPerRepeat = base.bladesPerRepeat;
                atlasDirty = true;
            }
            ratio("Coverage", &R::tall);
            ratio("Ground visibility", &R::visibility);
            ratio("Nominal (m)", &R::height, .15, 1.1);
            s.height = r.height;
            meshDirty |= slider("Lower (m)", m.low, b.low, .1, s.height);
            meshDirty |= slider("Upper (m)", m.high, b.high, s.height, 1.2);
            m.low = std::min(m.low, s.height);
            m.high = std::max(s.height, m.high);
            ratio("Seed head (m)", &R::maximum, std::max(.30, m.high), 1.4);
            r.maximum = std::max(r.maximum, m.high);
            ratio("Head ratio", &R::heads, 0, .2);
            meshDirty |= slider("Overlap", m.overlap, b.overlap, 0, .8);
            atlasDirty |= slider("Curvature", m.curvature, b.curvature, 0, 1);
            atlasDirty |= slider("Width variation", m.widthVariation, b.widthVariation, 0, 1);
            double sum = 0;
            size_t roots = 0;
            for (auto& [key, slice] : preview.patch.slices)
                for (auto& part : slice.strips[0])
                    for (auto& v : part.vertices)
                        if (v.v == 0 && v.u >= 0 && v.u < 8 && v.height > 0) {
                            sum += v.height;
                            ++roots;
                        }
            ImGui::Text("Mean sampled height %.3f m", roots ? sum / roots : 0.);
            properties(false);
            r.seed = s.seed;
            r.colorVariation = s.tintVariation;
            break;
        }
        case g::Rosettes:
            ratio("Density", &R::rosettes);
            ratio("Scale", &R::scale, .5, 1.5);
            break;
        case g::Flowers:
            ratio("Density", &R::flowers);
            break;
        case g::Material:
            if (reset) {
                s.rootColor = base.rootColor;
                s.midColor = base.midColor;
                s.tipColor = base.tipColor;
            }
            for (auto [name, c, initial] : {std::tuple{"Deep shadow", &m.shadow, b.shadow},
                                            {"Root", &s.rootColor, base.rootColor},
                                            {"Middle", &s.midColor, base.midColor},
                                            {"Tip", &s.tipColor, base.tipColor},
                                            {"Sunlit", &m.sun, b.sun}}) {
                if (reset)
                    *c = initial;
                float rgb[] = {float(*c >> 16) / 255, float((*c >> 8) & 255) / 255, float(*c & 255) / 255};
                if (ImGui::ColorEdit3(name, rgb, ImGuiColorEditFlags_DisplayHex)) {
                    *c = 0;
                    for (float v : rgb)
                        *c = (*c << 8) | unsigned(std::round(255 * std::clamp(v, 0.f, 1.f)));
                }
            }
            slider("Contact", m.contact, b.contact, 0, 1);
            break;
        case g::Wind:
            slider("Amplitude", s.windAmplitude, base.windAmplitude, 0, .30);
            slider("Frequency (Hz)", s.frequency, base.frequency, 0, 1.5);
            slider("Wavelength (m)", s.wavelength, base.wavelength, .5, 12);
            break;
        }
        ImGui::PopID();
        ImGui::EndTabItem();
    }
    ImGui::EndTabBar();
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
    double cx = 5.8 + .65 * std::sin(view.seconds * 1.7);
    auto atGround = [&](double u) { return p.surface.project(p.surface.arcAt(u), .75, 1.5).y; };
    std::array<prkos::paint::GrassContact, 2> feet{{{3.45f, float(atGround(3.45)), .32f, 0},
                                                    {float(cx), float(atGround(cx)), crawler ? .47f : 0.f,
                                                     float(1.105 * std::cos(view.seconds * 1.7))}}};
    view.motion.advance(feet, frozen ? 0 : ImGui::GetIO().DeltaTime);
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
    if (crawler) {
        double y = atGround(cx);
        list->AddEllipseFilled(at(cx, y - .28), {float(view.scale * .34), float(view.scale * .18)}, ink);
        for (int i : {-2, -1, 1, 2})
            list->AddLine(at(cx + .1 * i, y - .23), at(cx + .22 * i, y), ink, float(view.scale * .045));
        list->AddText(at(cx - .42, y - .72), IM_COL32_WHITE, "Crawler");
    }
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
            p.bed.strokes = current.bed.strokes;
            p.bed.gaps = current.bed.gaps;
        }
        if (plan.draw(p, current.style, width, 143)) {
            current.bed = p.bed;
            current.bed.region.reset();
            meshDirty = true;
        }
        ImGui::EndDisabled();
        if (p.style.profile) {
            heading("SECTION   /   FRONT TO BACK");
            double arc = 3.45;
            ImGui::SliderScalar("Arc", ImGuiDataType_Float, &section, &sectionStart, &sectionEnd, "%.2f m",
                                ImGuiSliderFlags_AlwaysClamp);
            arc = section;
            auto origin = ImGui::GetCursorScreenPos();
            auto* draw = ImGui::GetWindowDrawList();
            double w = p.depth(arc);
            float bottom = origin.y + 43;
            draw->AddLine({origin.x, bottom}, {origin.x + width, bottom}, IM_COL32_WHITE);
            for (auto& [key, slice] : p.slices)
                for (auto& part : slice.strips[0])
                    for (auto& v : part.vertices) {
                        if (v.v != 0 || std::abs(v.s - arc) > .23)
                            continue;
                        float x = origin.x + width * v.depth;
                        draw->AddLine({x, bottom}, {x, bottom - 34 * v.height}, IM_COL32(172, 220, 82, 245),
                                      4);
                    }
            ImGui::Dummy({width, 46});
            ImGui::Text("Width %.2f m   /   tall %.1f%%", w, p.tallFraction() * 100);
        }
    }
    ImGui::EndChild();
    ImGui::SameLine();
    ImGui::BeginChild("settings", {0, h}, ImGuiChildFlags_Borders);
    ImGui::BeginDisabled(compare);
    if (current.style.profile)
        meadowSettings();
    else if (ImGui::BeginTabBar("Patch style")) {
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
