#include "panels/workbench.hpp"
#include <algorithm>
#include <array>
#include <cstdio>
#include <utility>

namespace nursery {
namespace {
constexpr ImVec4 mint{.69f, .90f, .59f, 1}, subtle{.62f, .72f, .69f, 1}, ink{.09f, .17f, .13f, 1};
void section(const char* label) {
    ImGui::Spacing();
    ImGui::TextColored(mint, "%s", label);
    ImGui::Separator();
}
bool button(const char* text, float width, bool active = false) {
    if (active) {
        ImGui::PushStyleColor(ImGuiCol_Button, mint);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4{.76f, .95f, .68f, 1});
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4{.52f, .78f, .51f, 1});
        ImGui::PushStyleColor(ImGuiCol_Text, ink);
    }
    bool pressed = ImGui::Button(text, {width, 0});
    if (active) {
        ImGui::PopStyleColor(4);
    }
    return pressed;
}
bool slider(const char* label, double& value, double low, double high, const char* format = "%.2f") {
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(label);
    ImGui::SameLine(124);
    ImGui::SetNextItemWidth(-1);
    ImGui::PushID(label);
    bool changed = ImGui::SliderScalar("##value", ImGuiDataType_Double, &value, &low, &high, format,
                                       ImGuiSliderFlags_AlwaysClamp);
    ImGui::PopID();
    return changed;
}
bool anatomy(Studio& st) {
    auto& s = st.species;
    bool changed = false;
    section("Genotype");
    ImGui::TextColored(subtle, "%s", s.id.c_str());
    ImGui::SetNextItemWidth(125);
    ImGui::BeginDisabled(st.locked);
    changed |= ImGui::InputScalar("##seed", ImGuiDataType_U32, &s.seed);
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::Checkbox("Lock", &st.locked);
    ImGui::SameLine();
    if (button("New", -1)) {
        ++s.seed;
        changed = true;
    }
    section("Stem");
    changed |= slider("Height", s.height, .35, 2.50, "%.2f m");
    if (changed) {
        s.maxArc = std::max(s.height, s.maxArc);
        s.radius = std::min(s.height * .10, s.radius);
    }
    changed |= slider("Arc limit", s.maxArc, s.height, std::max(3.5, s.height + 1.), "%.2f m");
    changed |= slider("Radius", s.radius, .003, std::min(s.height * .10, .06), "%.3f m");
    changed |= slider("Curvature", s.curvature, 0, 2);
    changed |= slider("Max bend", s.maxWindDeg, 0, 60, "%.0f°");
    section("Leaves & flower");
    ImGui::SetNextItemWidth(155);
    const int before = s.nodes;
    if (ImGui::SliderInt("Nodes", &s.nodes, 1, 32, "%d", ImGuiSliderFlags_AlwaysClamp)) {
        for (int i = before; i < s.nodes; ++i) {
            s.optional |= 1u << i;
        }
        if (s.nodes < 32) {
            s.optional &= (1u << s.nodes) - 1;
        }
        changed = true;
    }
    ImGui::SetNextItemWidth(155);
    changed |= ImGui::SliderInt("Petals", &s.petals, 3, 32, "%d", ImGuiSliderFlags_AlwaysClamp);
    changed |= slider("Leaf length", s.leafLength, .1, .7, "%.2f m");
    changed |= slider("Bloom radius", s.flowerRadius, .06, .32, "%.2f m");
    bool recolour = ImGui::ColorEdit3("Leaves", s.leaf.data(), ImGuiColorEditFlags_NoInputs);
    ImGui::SameLine(124);
    recolour |= ImGui::ColorEdit3("Flower", s.petal.data(), ImGuiColorEditFlags_NoInputs);
    if (recolour && !changed) {
        st.recolour();
    }
    if (ImGui::TreeNode("Required leaves")) {
        for (int i = 0; i < s.nodes; ++i) {
            bool required = !(s.optional & (1u << i));
            ImGui::PushID(i);
            if (ImGui::Checkbox("##required", &required)) {
                s.optional ^= 1u << i;
                changed = true;
            }
            ImGui::SameLine();
            ImGui::Text("Node %d", i + 1);
            ImGui::PopID();
        }
        ImGui::TreePop();
    }
    return changed;
}
bool habitat(Studio& st) {
    section("Obstacles");
    ImGui::BeginDisabled(st.mode != Mode::Habitats);
    bool changed = slider("Wall offset", st.wall, .02, .8, "%.2f m");
    changed |= slider("Platform end", st.platform, -.5, .9, "%.2f m");
    changed |= slider("Ceiling", st.ceiling, .3, 1.8, "%.2f m");
    changed |= slider("Alcove radius", st.width, .05, 1, "%.2f m");
    changed |= slider("Depth Z", st.depth, -.4, .4, "%.2f m");
    ImGui::EndDisabled();
    section("Site");
    changed |= ImGui::Checkbox("Connected support", &st.support);
    changed |= ImGui::Checkbox("Suitable ground", &st.allowed);
    changed |= ImGui::Checkbox("Reserve passage", &st.reserved);
    changed |= slider("Light", st.light, 0, 1);
    changed |= slider("Light gradient", st.gradient, -1, 1);
    changed |= slider("Moisture", st.moisture, 0, 1);
    ImGui::TextWrapped(
        "Moisture affects planting density. Move an obstacle in depth to test a different plane.");
    if (button("Re-evaluate", -1)) {
        changed = true;
    }
    return changed;
}
void inspect(const Studio& st) {
    auto& p = st.plants[st.selected];
    auto& selection = p.selection;
    section("Selected specimen");
    ImGui::Text("Generator %d    /    Seed %u", veg::generatorVersion, p.species.seed);
    ImGui::Text("Density %.1f%%", selection.density * 100);
    if (auto* f = selection.best()) {
        ImGui::Text("Mesh %08X     %d triangles", f->meshId, int(p.mesh.size() / 3));
        ImGui::Text("Arc %.3f m    Height %.3f m", f->arc.back(), f->axis.back().y);
        ImGui::Text("Clearance %.3f m    Leaf area %.0f%%", f->clearance, 100 * f->leafArea);
        const auto& scores = selection.candidates[selection.chosen].scores;
        ImGui::Text("Size %.3f    Gap %.3f    Light %.3f", scores[0], scores[1], scores[2]);
        ImGui::Text("Crown %.3f    Motion %.3f", scores[3], scores[4]);
        if (ImGui::TreeNode("Retained branches")) {
            for (auto& branch : f->branches) {
                ImGui::Text("Node %d     %.0f%%     %+.0f°", branch.node, 100 * branch.scale,
                            branch.turn / veg::degree);
            }
            ImGui::TreePop();
        }
    } else {
        ImGui::TextColored({1, .65f, .4f, 1}, "%s", veg::name(selection.status));
    }
    section("Candidates");
    int i = 0;
    for (const auto& c : selection.candidates) {
        ImGui::TextColored(i == selection.chosen ? mint : subtle, "%s", veg::name(c.form.shape));
        ImGui::SameLine(80);
        ImGui::Text("%.0f%%", c.form.scale * 100);
        ImGui::SameLine(132);
        if (c.status == veg::Status::Accepted) {
            ImGui::TextColored(i == selection.chosen ? mint : subtle, "%.4f", c.score);
        } else {
            ImGui::TextColored({.95f, .66f, .49f, 1}, "%s", veg::name(c.status));
        }
        ++i;
    }
}
void constructionControls(Parts& p) {
    auto& r = p.recipe;
    section("Construction library");
    ImGui::SetNextItemWidth(-1);
    if (ImGui::BeginCombo("##geometry", r.geometry.c_str())) {
        for (auto& e : p.library.entries()) {
            if (ImGui::Selectable(e.id.c_str(), e.id == r.geometry)) {
                r.geometry = e.id;
            }
        }
        ImGui::EndCombo();
    }
    section("Shape");
    slider("Length", r.length, .1, 2, "%.3f m");
    slider("Radius", r.radius, .02, .7, "%.3f m");
    slider("Depth", r.depth, .05, 1);
    if (r.geometry != "ellipsoid") {
        slider("Base width", r.widths[0], .05, 1.8);
        slider("Mid width", r.widths[1], .05, 1.8);
        slider("Tip width", r.widths[2], .05, 1.8);
    }
    slider("Bend", r.bend, -.7, .7, "%.3f m");
    slider("Twist", r.twist, -180, 180, "%.1f deg");
    slider("Smoothing", r.crease, 0, 180, "%.1f deg");
    auto toggle = [&](const char* label, build::Modifier op) {
        bool active = std::ranges::find(r.order, op) != r.order.end();
        if (ImGui::Checkbox(label, &active)) {
            if (active) {
                if (op == build::Modifier::Lobes) {
                    r.order.insert(r.order.begin(), op);
                } else {
                    r.order.push_back(op);
                }
            } else {
                std::erase(r.order, op);
            }
        }
        return active;
    };
    if (toggle("Lobes", build::Modifier::Lobes)) {
        lobeControls(r.lobes);
    }
    if (toggle("Ruffle", build::Modifier::Ruffle)) {
        ruffleControls(r.ruffle);
    }
    section("Material");
    ImGui::SetNextItemWidth(-1);
    if (ImGui::BeginCombo("##material", r.material.c_str())) {
        for (auto& m : p.materials) {
            if (ImGui::Selectable(m.id.c_str(), m.id == r.material)) {
                r.material = m.id;
            }
        }
        ImGui::EndCombo();
    }
    for (auto& m : p.materials) {
        if (m.id == r.material) {
            ImGui::ColorButton("Base", {m.base[0], m.base[1], m.base[2], 1});
            ImGui::SameLine();
            ImGui::ColorButton("Tip", {m.tip[0], m.tip[1], m.tip[2], 1});
            ImGui::SameLine();
            ImGui::TextColored(subtle, "Rough %.2f   Metal %.2f", m.roughness, m.metallic);
        }
    }
    ImGui::SliderFloat("Gradient", &r.gradient, 0, 1, "%.2f", ImGuiSliderFlags_AlwaysClamp);
    ImGui::SliderFloat("Texture", &r.grain, 0, 1, "%.2f", ImGuiSliderFlags_AlwaysClamp);
    splineControls(r);
    pigmentControls(r);
    ImGui::BeginDisabled(p.shown == 3);
    ImGui::SliderFloat("Sun", &p.sun, 0, 1.5, "%.2f", ImGuiSliderFlags_AlwaysClamp);
    ImGui::EndDisabled();
    section("View");
    ImGui::BeginDisabled(p.detail == 4);
    ImGui::Checkbox("Handles", &p.guides);
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (button("Fit shape", 150)) {
        p.camera = {};
        const auto widest =
            r.geometry == "ellipsoid" ? 1. : *std::max_element(r.widths.begin(), r.widths.end());
        p.camera.zoom = float(1. / std::max(r.length, 2 * r.radius * widest + std::abs(r.bend)));
    }
    constexpr const char* modes[] = {"Automatic", "Full 3D", "Reduced 3D", "Projected 2D"};
    for (int i = 0; i < 4; i++) {
        if (i % 2) {
            ImGui::SameLine();
        }
        if (button(modes[i], 134, p.detail == i)) {
            p.detail = i;
        }
    }
    ImGui::BeginDisabled(!p.hasGpu());
    if (button("Compare all three", 276, p.detail == 4)) {
        p.detail = 4;
    }
    ImGui::EndDisabled();
}
} // namespace
void Workbench::files(Studio& studio, Meadow& meadow, Parts& parts) {
    constexpr const char* actions[] = {"Open", "Save as", "Export"};
    for (int i = 0; i < 3; ++i) {
        ImGui::SameLine();
        if (parts.enabled && i == 2) {
            if (button("Reset", 82)) {
                parts.recipe = {};
                parts.path.clear();
                parts.camera = {};
            }
            continue;
        }
        if (meadow.enabled && i == 1) {
            if (button("Reset", 82)) {
                meadow.imported = false;
                meadow.invalidate();
                meadow.camera = {};
                meadow.camera.zoom = meadow.longField ? 8.f / 3000 : meadow.flat ? .08f : 1.f;
                meadow.view = veg::View{};
                if (meadow.longField) {
                    meadow.view.centre.x = 1500;
                }
                meadow.room = 4;
                meadow.moisture = .75;
                notice.clear();
            }
            continue;
        }
        if (button(actions[i], 82, i == 2)) {
            operation = i;
            const auto suggested =
                parts.enabled
                    ? (parts.path.empty() ? std::filesystem::current_path() / "surface.construction.json"
                                          : parts.path)
                : i == 0 && !meadow.enabled
                    ? source
                    : std::filesystem::current_path() / (i == 1           ? "flower.plant.json"
                                                         : meadow.enabled ? "meadow.library.json"
                                                                          : "flower.mesh.json");
            std::snprintf(path, sizeof(path), "%s", suggested.string().c_str());
            notice.clear();
            overwrite = false;
            ImGui::OpenPopup("Plant file");
        }
    }
    if (ImGui::BeginPopupModal("Plant file", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextUnformatted(parts.enabled                      ? "Surface recipe (.construction.json)"
                               : meadow.enabled && operation != 1 ? "Vegetation library (.library.json)"
                               : operation == 2                   ? "Export selected form and mesh"
                                                                  : "Flower species (.plant.json)");
        if (operation == 0 && parts.enabled) {
            ImGui::TextColored(subtle, "Examples");
            for (const auto* name : {"leaf", "flute", "seed"}) {
                ImGui::SameLine();
                if (button(name, 110)) {
                    auto file = examples / (std::string(name) + ".construction.json");
                    std::snprintf(path, sizeof(path), "%s", file.string().c_str());
                    notice.clear();
                }
            }
        }
        if (operation == 0 && !meadow.enabled && !parts.enabled) {
            ImGui::TextColored(subtle, "Examples");
            ImGui::SameLine();
            if (button("Seed 241", 110)) {
                std::snprintf(path, sizeof(path), "%s", (examples / "flower.plant.json").string().c_str());
                notice.clear();
            }
            ImGui::SameLine();
            if (button("Aster", 110)) {
                std::snprintf(path, sizeof(path), "%s", (examples / "aster.plant.json").string().c_str());
                notice.clear();
            }
        }
        ImGui::SetNextItemWidth(610);
        if (ImGui::InputText("##file", path, sizeof(path))) {
            overwrite = false;
        }
        if (!notice.empty()) {
            ImGui::TextWrapped("%s", notice.c_str());
        }
        if (button(overwrite ? "Replace file" : actions[operation], 130, true)) {
            try {
                if (operation != 0 && !overwrite && std::filesystem::exists(path)) {
                    overwrite = true;
                    notice = "This file already exists.";
                } else {
                    if (parts.enabled) {
                        if (operation == 0) {
                            parts.open(path);
                        } else {
                            build::saveRecipe(parts.recipe, path, parts.library, parts.materials);
                            parts.path = path;
                        }
                    } else if (operation == 0) {
                        if (meadow.enabled) {
                            meadow.open(path);
                        } else {
                            studio.open(path);
                        }
                    } else if (operation == 1) {
                        veg::save(studio.species, path);
                    } else {
                        if (meadow.enabled) {
                            meadow.prepare(studio);
                            veg::exportLibrary(meadow.library, path);
                        } else {
                            studio.exportSelected(path);
                        }
                    }
                    if (operation != 2 && !meadow.enabled && !parts.enabled) {
                        source = path;
                    }
                    notice = std::string(operation == 0   ? "Opened "
                                         : operation == 1 ? "Saved "
                                                          : "Exported ") +
                             std::filesystem::path(path).filename().string();
                    ImGui::CloseCurrentPopup();
                }
            } catch (const std::exception& e) {
                notice = e.what();
            }
        }
        ImGui::SameLine();
        if (button("Cancel", 90)) {
            notice.clear();
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}
void Workbench::draw(Studio& st, Garden& garden, ImFont* title) {
    if (initial) {
        auto& style = ImGui::GetStyle();
        style.Colors[ImGuiCol_WindowBg] = {.061f, .097f, .098f, 1};
        style.Colors[ImGuiCol_ChildBg] = {.092f, .14f, .14f, 1};
        style.Colors[ImGuiCol_SliderGrab] = {.26f, .49f, .33f, 1};
        style.Colors[ImGuiCol_SliderGrabActive] = {.35f, .54f, .38f, 1};
        style.Colors[ImGuiCol_CheckMark] = mint;
        style.Colors[ImGuiCol_Separator] = {.20f, .30f, .29f, 1};
        style.ChildRounding = 6;
        initial = false;
    }
    ImGui::SetNextWindowPos({0, 0});
    ImGui::SetNextWindowSize(ImGui::GetIO().DisplaySize);
    ImGui::Begin("Nursery", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoScrollWithMouse);
    auto pos = ImGui::GetCursorScreenPos();
    ImGui::GetWindowDrawList()->AddEllipseFilled({pos.x + 20, pos.y + 10}, {11, 5},
                                                 IM_COL32(178, 229, 144, 255), -.76f);
    ImGui::GetWindowDrawList()->AddEllipseFilled({pos.x + 8, pos.y + 15}, {8, 4},
                                                 IM_COL32(104, 180, 118, 255), .76f);
    ImGui::SetCursorPosX(50);
    ImGui::PushFont(title);
    ImGui::TextColored(mint, "Nursery");
    ImGui::PopFont();
    ImGui::SameLine();
    ImGui::TextColored(subtle, "0.4");
    ImGui::SameLine(148);
    auto& editor = garden.assembly;
    auto& parts = garden.parts;
    auto& meadow = garden.meadow;
    constexpr const char* labels[] = {"Same genotype", "Four forms", "Seed variants"};
    for (int i = 0; i < 3; ++i) {
        if (i) {
            ImGui::SameLine();
        }
        if (button(labels[i], i == 0 ? 116 : 98,
                   !grass.active && !editor.active && !parts.enabled && !meadow.enabled &&
                       st.mode == Mode(i))) {
            grass.active = false;
            editor.active = false;
            parts.enabled = meadow.enabled = false;
            st.mode = Mode(i);
            st.rebuild();
        }
    }
    ImGui::SameLine();
    if (button("Field", 62, meadow.enabled)) {
        grass.active = false;
        editor.active = false;
        parts.enabled = false;
        meadow.enabled = true;
    }
    ImGui::SameLine();
    if (button("Library", 74, parts.enabled)) {
        grass.active = false;
        editor.active = false;
        parts.enabled = true;
        meadow.enabled = false;
        notice.clear();
    }
    ImGui::SameLine();
    if (button("Assembly", 90, editor.active)) {
        grass.active = false;
        parts.enabled = meadow.enabled = false;
        if (!editor.active) {
            try {
                editor.start(st.species);
                notice.clear();
            } catch (const std::exception& e) {
                notice = e.what();
            }
        }
    }
    ImGui::SameLine();
    if (button("Grass Patch", 110, grass.active)) {
        grass.active = true;
        editor.active = meadow.enabled = parts.enabled = false;
    }
    if (grass.active) {
        ImGui::Spacing();
        grass.draw();
        ImGui::End();
        return;
    }
    if (parts.enabled) {
        try {
            parts.ensureAssets();
        } catch (const std::exception& e) {
            parts.enabled = false;
            notice = e.what();
        }
    }
    ImGui::SameLine(ImGui::GetWindowWidth() - 288);
    ImGui::Dummy({0, 0});
    if (editor.active) {
        editor.files(st.species);
    } else {
        files(st, meadow, parts);
    }
    ImGui::Spacing();
    auto size = ImGui::GetContentRegionAvail();
    float height = size.y - 90;
    if (editor.active) {
        editor.draw(size.x, height, st.frame);
    } else {
        ImGui::BeginChild("Controls", {310, height}, ImGuiChildFlags_AlwaysUseWindowPadding);
        if (parts.enabled) {
            constructionControls(parts);
        } else if (meadow.enabled) {
            auto& v = meadow.view;
            section("Terrain");
            if (button("Meadow", 137, !meadow.flat && !meadow.longField)) {
                meadow.longField = false;
                meadow.flat = false;
                meadow.camera = {};
                meadow.camera.zoom = 1;
                v.centre.x = 50;
            }
            ImGui::SameLine();
            if (button("100 m flat", 137, meadow.flat)) {
                meadow.longField = false;
                meadow.flat = true;
                meadow.camera = {};
                meadow.camera.zoom = .08f;
                v.centre.x = 50;
            }
            if (button("3 km   /   300,000 blades", 282, meadow.longField)) {
                meadow.longField = true;
                meadow.flat = false;
                meadow.camera = {};
                meadow.camera.zoom = 8.f / 3000;
                v.centre.x = 1500;
            }
            slider("Camera X", v.centre.x, 0, meadow.longField ? 3000 : 100, "%.1f m");
            ImGui::Checkbox("Cell borders", &meadow.grid);
            ImGui::SameLine(150);
            ImGui::Checkbox("Depth planes", &v.layers);
            section("Vegetation");
            auto profile = [&](const char* label, double& value, double low, double high,
                               const char* format) {
                bool changed = slider(label, value, low, high, format);
                if ((changed && !ImGui::IsItemActive()) || ImGui::IsItemDeactivatedAfterEdit()) {
                    meadow.invalidate();
                }
            };
            profile("Headroom", meadow.room, 0, 4, "%.2f m");
            profile("Moisture", meadow.moisture, 0, 1, "%.2f");
            ImGui::Checkbox("Grass", &v.grassEnabled);
            ImGui::SameLine(150);
            ImGui::BeginDisabled(!v.soil);
            ImGui::Checkbox("Moss", &v.moss);
            ImGui::EndDisabled();
            ImGui::BeginDisabled(meadow.flat);
            ImGui::Checkbox("Flowers", &v.flowers);
            ImGui::EndDisabled();
            ImGui::SameLine(150);
            ImGui::Checkbox("Soil", &v.soil);
            section("Grass geometry");
            constexpr const char* modes[] = {"Automatic", "Blades", "Tufts", "Strip"};
            for (int i = 0; i < 4; ++i) {
                if (i % 2) {
                    ImGui::SameLine();
                }
                if (button(modes[i], 137, v.grass == veg::Grass(i))) {
                    v.grass = veg::Grass(i);
                }
            }
            section("Flower geometry");
            constexpr const char* flowerModes[] = {"Auto", "Full", "Reduced", "Coverage"};
            for (int i = 0; i < 4; ++i) {
                if (i % 2) {
                    ImGui::SameLine();
                }
                if (button(flowerModes[i], 137, v.flowerDetail == veg::FlowerDetail(i))) {
                    v.flowerDetail = veg::FlowerDetail(i);
                }
            }
            ImGui::Checkbox("SOKRAT", &garden.adaptive);
            ImGui::SameLine();
            ImGui::TextColored(subtle, "%s",
                               v.grass != veg::Grass::Automatic ||
                                       v.flowerDetail != veg::FlowerDetail::Automatic
                                   ? "Manual LOD"
                               : v.economical ? "Economy"
                                              : "Native scale");
            section("Frame");
            ImGui::Text("Flowers         %zu", meadow.field.flowerCount);
            ImGui::Text("Ground          %s",
                        modes[int(v.grass == veg::Grass::Automatic ? v.previous[1] : v.grass)]);
            ImGui::Text("Patches         %zu", meadow.visited);
            ImGui::Text("Blade samples   %zu / %zu", meadow.sources, meadow.field.sourceCount);
            if (meadow.renderer) {
                ImGui::Text("Draw calls      %zu", meadow.draws);
                ImGui::Text("Triangles       %zu", meadow.triangles);
                ImGui::Text("GPU buffers     %.2f MiB", meadow.bytes / 1048576.);
            } else {
                ImGui::TextColored(subtle, "Software preview");
            }
            section("Plant library");
            ImGui::TextColored(subtle, "%s",
                               meadow.imported ? "Imported library" : "Current species + examples");
            for (const auto& model : meadow.library.flowers) {
                ImGui::TextWrapped("%s", model.species.id.c_str());
            }
            if (meadow.imported && button("Use edited species", -1)) {
                meadow.imported = false;
                meadow.invalidate();
            }
        } else {
            for (int i = 0; i < 3; ++i) {
                if (i) {
                    ImGui::SameLine();
                }
                if (button(i == 0 ? "Species" : i == 1 ? "Habitat" : "Inspect", 86, tab == i)) {
                    tab = i;
                }
            }
            bool changed = false;
            if (tab == 0) {
                changed = anatomy(st);
            }
            if (tab == 1) {
                changed = habitat(st);
            }
            if (tab == 2) {
                inspect(st);
            }
            if (changed) {
                st.rebuild();
                notice.clear();
            }
            section("Camera");
            if (button("Fit plant", 137)) {
                garden.camera = {};
            }
            ImGui::SameLine();
            ImGui::BeginDisabled(!st.plants[st.selected].selection.best());
            if (button("Frame bloom", 137)) {
                garden.focus = garden.bloom = true;
            }
            ImGui::EndDisabled();
            ImGui::SetNextItemWidth(-1);
            ImGui::Combo("##Flower detail", &garden.detail,
                         "Automatic LOD\0Full geometry\0Reduced geometry\0");
            section("Overlays");
            ImGui::Checkbox("Axes", &garden.axes);
            ImGui::SameLine(139);
            ImGui::Checkbox("Capsules", &garden.capsules);
            ImGui::Checkbox("Bend limits", &garden.sectors);
            ImGui::SameLine(139);
            ImGui::Checkbox("Grid", &garden.grid);
            ImGui::Checkbox("Shadow", &garden.shadow);
            ImGui::SameLine(139);
            ImGui::Checkbox("1.75 m figure", &garden.reference);
        }
        ImGui::EndChild();
        ImGui::SameLine(330);
        bool ready = false;
        if (meadow.enabled) {
            try {
                ready = meadow.prepare(st, false);
            } catch (const std::exception& e) {
                notice = e.what();
                meadow.enabled = false;
            }
        }
        if (parts.enabled) {
            parts.draw(ImGui::GetContentRegionAvail().x, height);
        } else if (meadow.enabled && !ready) {
            ImGui::GetWindowDrawList()->AddText(ImGui::GetCursorScreenPos(), ImGui::GetColorU32(mint),
                                                "Preparing vegetation...");
            ImGui::Dummy({ImGui::GetContentRegionAvail().x, height});
        } else if (meadow.enabled) {
            meadow.draw(st, ImGui::GetContentRegionAvail().x, height);
        } else {
            garden.draw(st, ImGui::GetContentRegionAvail().x, height);
        }
    }
    ImGui::Spacing();
    ImGui::Separator();
    if (parts.enabled) {
        ImGui::SetNextItemWidth(240);
        ImGui::SliderFloat("Zoom", &parts.camera.zoom, .02f, 12.f, "%.2fx",
                           ImGuiSliderFlags_Logarithmic | ImGuiSliderFlags_AlwaysClamp);
        ImGui::SameLine();
        ImGui::TextColored(mint, "%s",
                           parts.path.empty() ? "New construction" : parts.path.filename().string().c_str());
        ImGui::TextColored(
            subtle, "%s",
            notice.empty()
                ? "Scroll to zoom. Drag to pan. Save as stores the shape and shared material reference."
                : notice.c_str());
        ImGui::End();
        return;
    }
    if (button(st.paused ? "Play" : "Pause", 70)) {
        st.paused = !st.paused;
    }
    ImGui::SameLine();
    if (button("Restart", 80)) {
        st.frame.seconds = 0;
        st.frame.growth = 0;
        st.paused = false;
    }
    ImGui::SameLine();
    float track = (size.x - 310) / 3.6f;
    ImGui::SetNextItemWidth(track);
    float growth = float(st.frame.growth * 100);
    if (ImGui::SliderFloat("Growth", &growth, 0, 100, "%.0f%%", ImGuiSliderFlags_AlwaysClamp)) {
        st.frame.growth = growth * .01;
        st.paused = true;
    }
    ImGui::SameLine();
    float wind = float(st.frame.wind);
    ImGui::SetNextItemWidth(track * .85f);
    if (ImGui::SliderFloat("Wind", &wind, -1, 1, "%+.2f", ImGuiSliderFlags_AlwaysClamp)) {
        st.frame.wind = wind;
    }
    ImGui::SameLine();
    float contact = float(st.frame.contact / veg::degree);
    ImGui::SetNextItemWidth(track * .75f);
    if (ImGui::SliderFloat("Touch", &contact, -60, 60, "%+.0f°", ImGuiSliderFlags_AlwaysClamp)) {
        st.frame.contact = contact * veg::degree;
    }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(track * .55f);
    ImGui::SliderFloat("Zoom",
                       editor.active    ? &editor.camera.zoom
                       : meadow.enabled ? &meadow.camera.zoom
                                        : &garden.camera.zoom,
                       meadow.enabled ? .002f : .1f, meadow.enabled ? 128.f : 512.f, "%.3fx",
                       ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_Logarithmic);
    float time = float(st.frame.seconds);
    ImGui::SetNextItemWidth(158);
    if (ImGui::DragFloat("Time", &time, .02f, 0, 3600, "%.2f s", ImGuiSliderFlags_AlwaysClamp)) {
        st.frame.seconds = time;
        st.paused = true;
    }
    if (editor.active) {
        for (auto [caption, age] : std::array<std::pair<const char*, double>, 4>{
                 {{"Leaves", .57}, {"Bud", .84}, {"Opening", .92}, {"Bloom", 1}}}) {
            ImGui::SameLine();
            if (ImGui::SmallButton(caption)) {
                st.frame.growth = age;
                st.frame.seconds = age * st.duration;
                st.paused = true;
            }
        }
        ImGui::SameLine();
        ImGui::SetNextItemWidth(125);
        float seconds = float(st.duration);
        if (ImGui::SliderFloat("Duration", &seconds, 1, 30, "%.1f s", ImGuiSliderFlags_AlwaysClamp)) {
            st.duration = seconds;
        }
    }
    ImGui::SameLine();
    if (garden.median > 0 && !editor.active) {
        ImGui::TextColored(subtle, "Submit %.2f ms  p95 %.2f  |", garden.median, garden.p95);
        ImGui::SameLine();
    }
    ImGui::TextColored(
        subtle, "  %s    /    %s", backend.c_str(),
        editor.active
            ? (editor.message.empty() ? "Pick a part or drag its gold tip." : editor.message.c_str())
        : notice.empty()
            ? meadow.enabled
                  ? "Drag to pan. Scroll to zoom. Hold the right mouse button to bend plants on the ground "
                    "plane."
                  : "Scroll to zoom. Drag to pan. Double-click to focus. Right drag to bend."
            : notice.c_str());
    ImGui::End();
}
} // namespace nursery
