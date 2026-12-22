#include "panels/workbench.hpp"
#include <algorithm>
#include <cstdio>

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
} // namespace
void Workbench::files(Studio& studio) {
    constexpr const char* actions[] = {"Open", "Save as", "Export"};
    for (int i = 0; i < 3; ++i) {
        ImGui::SameLine();
        if (button(actions[i], 82, i == 2)) {
            operation = i;
            const auto suggested = i == 0 ? source
                                          : std::filesystem::current_path() /
                                                (i == 1 ? "flower.plant.json" : "flower.mesh.json");
            std::snprintf(path, sizeof(path), "%s", suggested.string().c_str());
            notice.clear();
            overwrite = false;
            ImGui::OpenPopup("Plant file");
        }
    }
    if (ImGui::BeginPopupModal("Plant file", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextUnformatted(operation == 2 ? "Export selected form and mesh"
                                              : "Flower species (.plant.json)");
        if (operation == 0) {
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
                    if (operation == 0) {
                        studio.open(path);
                    } else if (operation == 1) {
                        veg::save(studio.species, path);
                    } else {
                        studio.exportSelected(path);
                    }
                    if (operation != 2) {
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
    ImGui::TextColored(subtle, "0.1");
    ImGui::SameLine(330);
    constexpr const char* labels[] = {"Same genotype", "Four forms", "Seed variants"};
    for (int i = 0; i < 3; ++i) {
        if (i) {
            ImGui::SameLine();
        }
        if (button(labels[i], i == 0 ? 138 : 113, st.mode == Mode(i)) && st.mode != Mode(i)) {
            st.mode = Mode(i);
            st.rebuild();
        }
    }
    ImGui::SameLine(ImGui::GetWindowWidth() - 288);
    ImGui::Dummy({0, 0});
    files(st);
    ImGui::Spacing();
    auto size = ImGui::GetContentRegionAvail();
    float height = size.y - 90;
    ImGui::BeginChild("Controls", {310, height}, ImGuiChildFlags_AlwaysUseWindowPadding);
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
    ImGui::EndChild();
    ImGui::SameLine(330);
    garden.draw(st, ImGui::GetContentRegionAvail().x, height);
    ImGui::Spacing();
    ImGui::Separator();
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
    ImGui::SliderFloat("Zoom", &garden.zoom, .5f, 2, "%.2fx", ImGuiSliderFlags_AlwaysClamp);
    float time = float(st.frame.seconds);
    ImGui::SetNextItemWidth(158);
    if (ImGui::DragFloat("Time", &time, .02f, 0, 3600, "%.2f s", ImGuiSliderFlags_AlwaysClamp)) {
        st.frame.seconds = time;
        st.paused = true;
    }
    ImGui::SameLine();
    ImGui::TextColored(
        subtle, "  %s    /    %s", backend.c_str(),
        notice.empty()
            ? "Double-click a plot to focus or return. Hold the right mouse button to bend the plant."
            : notice.c_str());
    ImGui::End();
}
} // namespace nursery
