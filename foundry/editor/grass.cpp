#include "levelEditor.hpp"
#include "prkos/runtime/grassSurface.hpp"
#include <algorithm>
#include <cmath>
#include <misc/cpp/imgui_stdlib.h>

namespace foundry {
void LevelEditor::grassWindow() {
    namespace g = prkos::grass;
    if (!patchesOpen) {
        return;
    }
    ImGui::SetNextWindowSize({655, 535}, ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Vegetation / Meadow and Grass Patch", &patchesOpen)) {
        ImGui::End();
        return;
    }
    auto& edit = grassEdit;
    const auto& settings = session.document().vegetation;
    auto& beds = settings.patches;
    if (edit.revision != session.currentRevision() || edit.level != file) {
        edit.revision = session.currentRevision();
        edit.level = file;
        edit.walks = prkos::paint::grassWalks(session.builtGround());
        edit.selected = std::min(edit.selected, int(beds.size()) - 1);
        edit.reload = true;
    }
    if (edit.walks.empty()) {
        ImGui::TextDisabled("Draw a walk or platform first.");
        ImGui::End();
        return;
    }
    ImGui::SetNextItemWidth(210);
    if (ImGui::BeginCombo("Surface", edit.selected < 0 ? "New surface" : beds[edit.selected].id.c_str())) {
        for (int i = -1; i < int(beds.size()); ++i) {
            if (ImGui::Selectable(i < 0 ? "New surface" : beds[i].id.c_str(), i == edit.selected)) {
                edit.selected = i;
                edit.reload = true;
            }
        }
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    if (ImGui::Button("New")) {
        edit.selected = -1;
        edit.reload = true;
    }
    ImGui::SameLine();
    if (edit.selected >= 0 && ImGui::Button("Remove surface")) {
        auto next = settings;
        next.patches.erase(next.patches.begin() + edit.selected);
        session.setVegetation(next);
        edit.selected = -1;
        edit.dirty = false;
        ImGui::End();
        return;
    }
    auto& p = edit.patch;
    auto selectWalk = [&](auto& path) {
        p.bed = {};
        p.bed.walk = prkos::idText(path.id);
        p.bed.left = path.points.front().x;
        p.bed.right = path.points.back().x;
        unsigned n = 0;
        do {
            p.bed.id = "patch-" + std::to_string(++n);
        } while (std::ranges::find(beds, p.bed.id, &g::Bed::id) != beds.end());
        edit.reload = true;
    };
    if (edit.reload) {
        if (edit.selected < 0) {
            selectWalk(edit.walks.front());
        } else {
            p.bed = beds[edit.selected];
        }
        edit.plan = {};
        edit.style = p.bed.style;
    }
    if (edit.selected < 0) {
        ImGui::SetNextItemWidth(260);
        if (ImGui::BeginCombo("Walk", p.bed.walk.c_str())) {
            for (auto& path : edit.walks) {
                std::string label = prkos::idText(path.id) + "   " +
                                    std::to_string(int(path.points.front().x)) + " to " +
                                    std::to_string(int(path.points.back().x)) + " m";
                if (ImGui::Selectable(label.c_str())) {
                    selectWalk(path);
                }
            }
            ImGui::EndCombo();
        }
    }
    auto it = std::ranges::find(edit.walks, prkos::idFromText(p.bed.walk), &prkos::Path::id);
    if (it == edit.walks.end()) {
        ImGui::TextUnformatted("The selected walk no longer exists.");
        ImGui::End();
        return;
    }
    auto& bed = p.bed;
    auto refresh = [&] {
        auto size = bed.gaps.size();
        prkos::paint::reserveClearings(p, settings.clearings);
        p.rasterize();
        bed.gaps.resize(size);
    };
    bool changed = false;
    ImGui::Text("One style applies to all of %s on %s   /   x %.2f to %.2f m", bed.id.c_str(),
                bed.walk.c_str(), bed.left, bed.right);
    ImGui::SetNextItemWidth(205);
    if (ImGui::BeginCombo("Profile", bed.style.c_str())) {
        for (auto name : {"moss.grass.json", "meadow.grass.json", "wild.grass.json", "pitoma.grass.json",
                          "bujna.grass.json", "divlja.grass.json"}) {
            if (ImGui::Selectable(name, name == bed.style)) {
                edit.style = name;
                changed = true;
            }
        }
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(180);
    ImGui::InputText("##file", &edit.style);
    ImGui::SameLine();
    changed |= ImGui::Button("Load style");
    if (edit.reload || changed) {
        try {
            if (std::filesystem::path(edit.style).filename() != edit.style ||
                !edit.style.ends_with(".grass.json")) {
                throw std::invalid_argument(
                    "Enter a .grass.json filename next to the level or in assets/vegetation");
            }
            auto local = file.parent_path() / edit.style;
            auto bundled = prkos::platform::assetRoot() / "vegetation" / edit.style;
            p.style = g::load(!file.empty() && std::filesystem::exists(local) ? local : bundled);
            if (changed) {
                if (p.style.profile) {
                    auto defaults = p.style.profile->defaults;
                    if (bed.region) {
                        defaults.outline = bed.region->outline;
                        defaults.landings = bed.region->landings;
                    }
                    bed.region = defaults;
                    bed.flowers = false;
                } else
                    bed.region.reset();
            }
            bed.style = edit.style;
            edit.error.clear();
        } catch (const std::exception& e) {
            edit.error = e.what();
            changed = false;
        }
        p.surface = prkos::paint::grassSurface(*it, bed.left, bed.right);
        if (p.surface.line.size() < 2) {
            ImGui::TextUnformatted("The walk no longer intersects this surface.");
            ImGui::End();
            return;
        }
        refresh();
        edit.reload = false;
    }
    if (bed.widths.empty()) {
        ImGui::SetNextItemWidth(155);
        float width = float(bed.depth);
        if (ImGui::SliderFloat("Depth", &width, .125f, 8.f, "%.3f m", ImGuiSliderFlags_AlwaysClamp)) {
            bed.depth = width;
            changed = true;
        }
    } else {
        ImGui::TextDisabled("Variable depth   /   %zu keys", bed.widths.size());
    }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(155);
    float front = float(bed.front);
    if (ImGui::SliderFloat("Forward", &front, 0.f, .4f, "%.2f m", ImGuiSliderFlags_AlwaysClamp)) {
        bed.front = front;
        changed = true;
    }
    ImGui::SetItemTooltip(
        "How much further forward the front row stands: over the edge of the rock's plate.");
    ImGui::SameLine();
    ImGui::Checkbox("Page seams", &edit.plan.seams);
    ImGui::SameLine();
    ImGui::Checkbox("Distance", &edit.plan.distance);
    ImGui::SameLine();
    if (!bed.region)
        changed |= ImGui::Checkbox("Flowers", &bed.flowers);
    else {
        auto& m = *bed.region;
        ImGui::Text("Tall target %.1f%% / actual %.1f%%   walk 0.50", 100 * m.target(),
                    100 * p.tallFraction());
        double length = p.surface.line.back().arc;
        if (ImGui::Button("Whole surface")) {
            m.outline.clear();
            m.threshold = -1;
            changed = true;
        }
        ImGui::SameLine();
        if (ImGui::Button("Fill visible interval")) {
            double a = std::min(double(edit.plan.start), length), b = std::min(length, a + edit.plan.span);
            m.outline = {{a, 0}, {b, 0}, {b, 256}, {a, 256}};
            m.threshold = -1;
            changed = true;
        }
        ImGui::SameLine();
        int n = edit.plan.selected;
        ImGui::BeginDisabled(n < 0 || n >= int(bed.strokes.size()) || !bed.strokes[n].polygon);
        if (ImGui::Button("Use selected polygon")) {
            m.outline.clear();
            for (auto q : bed.strokes[n].path)
                m.outline.push_back({q.s, q.d});
            bed.strokes.erase(bed.strokes.begin() + n);
            edit.plan.selected = -1;
            m.threshold = -1;
            changed = true;
        }
        ImGui::EndDisabled();
        if (ImGui::CollapsingHeader("Meadow distribution and shadows")) {
            for (auto f : g::regionFields) {
                ImGui::SetNextItemWidth(220);
                if (ImGui::SliderScalar(f.name, ImGuiDataType_Double, &(m.*f.field), &f.lo, &f.hi, "%.3f",
                                        ImGuiSliderFlags_AlwaysClamp)) {
                    if (f.field == &g::MeadowRegion::front || f.field == &g::MeadowRegion::back ||
                        f.field == &g::MeadowRegion::clustering || f.field == &g::MeadowRegion::tall ||
                        f.field == &g::MeadowRegion::visibility)
                        m.threshold = -1;
                    m.maximum = std::max(m.maximum, m.height);
                    changed = true;
                }
            }
            ImGui::Text("Front / back %.2f / %.2f", m.frontWeight(), 1 - m.frontWeight());
            if (ImGui::InputScalar("Seed", ImGuiDataType_U32, &m.seed)) {
                changed = true;
                m.threshold = -1;
            }
            changed |= ImGui::Checkbox("Interaction", &m.interaction);
            ImGui::SameLine();
            changed |= ImGui::Checkbox("Receive shadows", &m.receive);
            float rgb[] = {float(m.tint >> 16) / 255, float((m.tint >> 8) & 255) / 255,
                           float(m.tint & 255) / 255};
            if (ImGui::ColorEdit3("Shadow tint", rgb, ImGuiColorEditFlags_DisplayHex)) {
                m.tint = 0;
                for (float c : rgb)
                    m.tint = (m.tint << 8) | unsigned(std::round(255 * std::clamp(c, 0.f, 1.f)));
                changed = true;
            }
            if (ImGui::Button("Mark landing at interval start")) {
                m.landings.push_back(edit.plan.start);
                changed = true;
            }
            ImGui::SameLine();
            if (ImGui::Button("Mark both ends")) {
                m.landings = {0, length};
                changed = true;
            }
            ImGui::SameLine();
            if (ImGui::Button("Clear landings")) {
                m.landings.clear();
                changed = true;
            }
            ImGui::TextDisabled("Exclude locks a gap. Erase overrides all manual and automatic additions.");
        }
    }
    float l = float(p.style.length), w = float(p.style.width), angle = float(p.style.angle);
    ImGui::SetNextItemWidth(125);
    ImGui::SliderFloat("L", &l, .125f, 32, "%.2f m", ImGuiSliderFlags_AlwaysClamp);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(125);
    ImGui::SliderFloat("W", &w, .125f, 8, "%.2f m", ImGuiSliderFlags_AlwaysClamp);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(125);
    ImGui::SliderFloat("Angle", &angle, -180, 180, "%.1f deg", ImGuiSliderFlags_AlwaysClamp);
    p.style.length = l;
    p.style.width = w;
    p.style.angle = angle;
    changed |= edit.plan.draw(p, p.style, ImGui::GetContentRegionAvail().x - 6, 145);
    if (changed) {
        refresh();
        edit.dirty = true;
    }
    if (edit.dirty && !edit.plan.dragging && !ImGui::IsAnyItemActive()) {
        auto next = settings;
        if (edit.selected < 0) {
            next.patches.push_back(bed);
        } else {
            next.patches[edit.selected] = bed;
        }
        try {
            session.setVegetation(next);
            edit.selected = edit.selected < 0 ? int(next.patches.size()) - 1 : edit.selected;
            edit.revision = session.currentRevision();
            edit.error.clear();
            showVegetation(true);
        } catch (const std::exception& e) {
            edit.error = e.what();
            edit.reload = true;
        }
        edit.dirty = false;
    }
    if (!edit.error.empty()) {
        ImGui::TextWrapped("%s", edit.error.c_str());
    }
    ImGui::TextDisabled("%zu strokes   /   %zu pages    /    Save the level to keep changes",
                        p.bed.strokes.size(), p.mask.pages.size());
    bool game = settings.inGame;
    if (ImGui::Checkbox("Show in game", &game)) {
        auto next = settings;
        next.inGame = game;
        session.setVegetation(next);
    }
    ImGui::End();
}
} // namespace foundry
