#include "toolkit/grassPlan.hpp"
#include <algorithm>
#include <cmath>
#include <imgui.h>

namespace toolkit {
bool GrassPlan::draw(prkos::grass::Patch& patch, prkos::grass::Brush brush, float width, float height) {
    namespace g = prkos::grass;
    auto& bed = patch.bed;
    auto& strokes = bed.strokes;
    auto& m = patch.mask;
    auto& io = ImGui::GetIO();
    bool changed = false;
    float length = float(patch.surface.line.back().arc), depth = float(bed.depth);
    for (auto k : bed.widths) {
        depth = std::max(depth, float(k[1]));
    }
    float visible = std::min(span, length);
    start = std::clamp(start, 0.f, length - visible);
    ImGui::SetNextItemWidth(116);
    if (ImGui::Combo("##tool", &tool, "Move\0Stamp\0Stroke\0Polygon\0Exclude\0")) {
        pending.clear();
        dragging = false;
    }
    ImGui::SameLine();
    ImGui::Checkbox("Erase", &erase);
    ImGui::SameLine();
    ImGui::Checkbox("Grid", &grid);
    if (tool == 2) {
        ImGui::SetNextItemWidth(170);
        ImGui::SliderFloat("End width", &pressure, .15f, 3.f, "%.2f x", ImGuiSliderFlags_AlwaysClamp);
    }
    if (tool == 3) {
        ImGui::TextDisabled("Click vertices, double-click to close. Right-click cancels.");
    }
    if (length > 10) {
        ImGui::SetNextItemWidth(width * .52f);
        ImGui::SliderFloat("##start", &start, 0, length - visible, "From %.1f m",
                           ImGuiSliderFlags_AlwaysClamp);
        ImGui::SameLine();
        ImGui::SetNextItemWidth(-1);
        ImGui::SliderFloat("##span", &span, 2, length, "Span %.1f m", ImGuiSliderFlags_AlwaysClamp);
    }
    auto a = ImGui::GetCursorScreenPos();
    ImVec2 z{a.x + width, a.y + height};
    auto* list = ImGui::GetWindowDrawList();
    list->AddRectFilled(a, z, IM_COL32(178, 129, 73, 255), 4);
    list->PushClipRect(a, z, true);
    auto at = [&](double s, double d) {
        return ImVec2(a.x + float(s - start) * width / visible, z.y - float(d) * height / depth);
    };
    double q = m.q();
    for (int x = int(start / q); x * q < start + visible; ++x) {
        for (int y = 0; y * q < depth; ++y) {
            auto u = at(x * q, (y + 1) * q), v = at((x + 1) * q, y * q);
            int alpha = m.coverage(x, y);
            if (bed.region && patch.cover.bits(x, y)) {
                list->AddRectFilled(u, v, IM_COL32(133, 150, 62, 220));
            }
            if (alpha) {
                float e = std::min(1.f, m.distance(x, y) / float(patch.style.edgeWidth));
                auto color = distance ? IM_COL32(22 + int(215 * e), 50 + int(167 * e), 91, alpha)
                                      : IM_COL32(53 + int(76 * e), 80 + int(98 * e), 54 + int(22 * e), alpha);
                list->AddRectFilled(u, v, color);
            } else if (!patch.allowed((x + .5) * q, (y + .5) * q)) {
                list->AddRectFilled(u, v, IM_COL32(82, 53, 52, 200));
            }
        }
        if ((grid || x % m.resolution == 0) && width / visible > 8) {
            list->AddLine(at(x * q, 0), at(x * q, depth),
                          IM_COL32(255, 244, 218, x % m.resolution ? 28 : 70));
        }
        if (seams && x % (8 * m.resolution) == 0) {
            list->AddLine(at(x * q, 0), at(x * q, depth), IM_COL32(255, 156, 56, 255), 2);
        }
    }
    if (bed.region) {
        for (int x = int(start / q); x * q < start + visible; ++x) {
            double s = x * q;
            for (double band : {.5, .7})
                list->AddLine(at(s, patch.depth(s) * band), at(s + q, patch.depth(s + q) * band),
                              band == .5 ? IM_COL32(248, 246, 211, 235) : IM_COL32(144, 194, 225, 230), 1.5);
        }
        for (double s : bed.region->landings)
            list->AddLine(at(s, 0), at(s, patch.depth(s)), IM_COL32(255, 137, 35, 255), 3);
    }
    for (int y = 0; y * q < depth; ++y) {
        if (grid) {
            list->AddLine(at(start, y * q), at(start + visible, y * q), IM_COL32(255, 244, 218, 28));
        }
        if (seams && y % (2 * m.resolution) == 0) {
            list->AddLine(at(start, y * q), at(start + visible, y * q), IM_COL32(255, 156, 56, 255), 2);
        }
    }
    for (size_t i = 0; i < strokes.size(); ++i) {
        auto p = strokes[i].path.front();
        auto center = at(p.s, p.d);
        list->AddCircleFilled(center, 4, IM_COL32(31, 47, 38, 235));
        list->AddCircle(center, int(i) == selected ? 7 : 4, IM_COL32(246, 242, 199, 255), 0, 1.5f);
    }
    ImGui::InvisibleButton("##paint", {width, height});
    g::Point cursor{start + std::clamp((io.MousePos.x - a.x) / width, 0.f, 1.f) * visible,
                    std::clamp((z.y - io.MousePos.y) / height, 0.f, 1.f) * depth};
    auto add = [&](std::vector<g::Point> points, bool polygon = false) {
        unsigned id = 1;
        for (auto& stroke : strokes) {
            id = std::max(id, stroke.id + 1);
        }
        auto stroke = g::stamp(id, brush, 0, 0);
        stroke.path = std::move(points);
        stroke.erase = erase;
        stroke.polygon = polygon;
        selected = int(strokes.size());
        strokes.push_back(std::move(stroke));
        changed = true;
    };
    if (ImGui::IsItemHovered()) {
        if (tool == 1 || tool == 2) {
            list->AddEllipse(
                io.MousePos,
                {float(.5 * brush.length * width / visible), float(.5 * brush.width * height / depth)},
                IM_COL32(255, 253, 218, 200), float(-brush.angle * .01745329));
        }
        if (ImGui::IsMouseClicked(1)) {
            pending.clear();
            dragging = false;
        }
        if (ImGui::IsMouseClicked(0)) {
            anchor = cursor;
            if (tool == 0) {
                selected = -1;
                float best = 28;
                for (size_t i = 0; i < strokes.size(); ++i) {
                    auto p = strokes[i].path.front();
                    auto loc = at(p.s, p.d);
                    float d = std::hypot(loc.x - io.MousePos.x, loc.y - io.MousePos.y);
                    if (d < best) {
                        best = d;
                        selected = int(i);
                    }
                }
                dragging = selected >= 0;
            } else if (tool == 1) {
                add({cursor});
            } else if (tool == 3) {
                if (ImGui::IsMouseDoubleClicked(0) && pending.size() >= 3) {
                    add(pending, true);
                    pending.clear();
                } else {
                    pending.push_back(cursor);
                }
            } else {
                pending = {cursor};
                dragging = true;
            }
        }
    }
    if (dragging && tool == 0 && selected >= 0 && selected < int(strokes.size()) &&
        ImGui::IsMouseDragging(0)) {
        for (auto& point : strokes[selected].path) {
            point.s += cursor.s - anchor.s;
            point.d += cursor.d - anchor.d;
        }
        changed = true;
        anchor = cursor;
    }
    if (dragging && tool == 2 && !pending.empty()) {
        if (std::hypot(pending.back().s - cursor.s, pending.back().d - cursor.d) > q * .5) {
            pending.push_back(cursor);
        }
    }
    for (size_t i = 1; i < pending.size(); ++i) {
        auto u = pending[i - 1], v = pending[i];
        list->AddLine(at(u.s, u.d), at(v.s, v.d), IM_COL32(247, 236, 215, 255), 2);
    }
    if (tool == 4 && dragging) {
        list->AddRect(at(anchor.s, anchor.d), at(cursor.s, cursor.d), IM_COL32(255, 100, 92, 255));
    }
    if (dragging && !ImGui::IsMouseDown(0)) {
        if (tool == 2 && !pending.empty()) {
            for (size_t k = 0; k < pending.size(); ++k) {
                pending[k].scale =
                    std::lerp(1., double(pressure), double(k) / std::max(size_t(1), pending.size() - 1));
            }
            add(pending);
        }
        if (tool == 4 && anchor.s != cursor.s && anchor.d != cursor.d) {
            bed.gaps.push_back({std::min(anchor.s, cursor.s), std::max(anchor.s, cursor.s),
                                std::min(anchor.d, cursor.d), std::max(anchor.d, cursor.d)});
            changed = true;
        }
        dragging = false;
        pending.clear();
    }
    list->PopClipRect();
    ImGui::TextDisabled("%.2f x %.2f m   /   %.5g m grid", visible, depth, q);
    if (brush.width * std::min(pressure, 1.f) < 2 * q) {
        ImGui::TextColored({1, .72f, .28f, 1}, "Below two grid cells");
    }
    if (ImGui::Checkbox("Fine grid (4x cells)", &bed.fine)) {
        changed = true;
    }
    if (selected >= 0 && selected < int(strokes.size())) {
        if (ImGui::Button("Reshape selected")) {
            auto& stroke = strokes[selected];
            stroke.brush = brush;
            stroke.phases = g::stamp(stroke.id, brush, 0, 0).phases;
            changed = true;
        }
        ImGui::SameLine();
        if (ImGui::Button("Delete")) {
            strokes.erase(strokes.begin() + selected);
            selected = -1;
            changed = true;
        }
    }
    if (!bed.gaps.empty() && ImGui::Button("Remove last exclusion")) {
        bed.gaps.pop_back();
        changed = true;
    }
    return changed;
}
} // namespace toolkit
