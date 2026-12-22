#include "view/garden.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <imgui.h>

namespace nursery {
namespace {
using veg::Vec2;
constexpr ImU32 accent = IM_COL32(171, 228, 155, 255);
constexpr ImU32 white = IM_COL32(226, 237, 230, 255);
constexpr ImU32 muted = IM_COL32(152, 176, 171, 255);

struct Plot {
    ImDrawList* draw;
    ImVec2 origin;
    float scale;
    ImVec2 at(Vec2 p) const {
        return {origin.x + float(p.x) * scale, origin.y - float(p.y) * scale};
    }
    void background(ImVec2 a, ImVec2 b, bool grid, bool support, bool shadow, double growth) const {
        const auto top = IM_COL32(25, 42, 45, 255), bottom = IM_COL32(44, 68, 61, 255);
        draw->AddRectFilledMultiColor(a, b, top, top, bottom, bottom);
        // The major rulings are half metres in all views, even in the close-up.
        if (grid) {
            for (int i = int(std::floor((a.x - origin.x) * 4 / scale)); i * scale * .25f < b.x - origin.x;
                 ++i) {
                const auto line = IM_COL32(163, 202, 185, i % 2 ? 13 : 24);
                float x = at({i * .25, 0}).x;
                draw->AddLine({x, a.y}, {x, origin.y}, line);
            }
            for (int i = std::max(1, int(std::floor((origin.y - b.y) * 4 / scale)));
                 i * scale * .25f < origin.y - a.y; ++i) {
                float y = at({0, i * .25}).y;
                draw->AddLine({a.x, y}, {b.x, y}, IM_COL32(163, 202, 185, i % 2 ? 13 : 24));
                if (i % 2 == 0 && y > a.y + 42) {
                    char label[32];
                    std::snprintf(label, sizeof(label), "%.1f", i * .25);
                    draw->AddText({a.x + 12, y - 19}, muted, label);
                }
            }
        }
        if (origin.y < b.y) {
            draw->AddRectFilled({a.x, std::max(origin.y, a.y)}, b, IM_COL32(23, 36, 36, 255));
        }
        if (support) {
            draw->AddLine({a.x, origin.y}, {b.x, origin.y}, IM_COL32(126, 161, 123, 255), 2);
            for (int i = int(std::floor((a.x - origin.x) * 10 / scale)); i * scale * .1f < b.x - origin.x;
                 ++i) {
                float x = at({i * .1, 0}).x;
                draw->AddLine({x, origin.y + 2}, {x, origin.y + (i % 5 == 0 ? 10 : 5)},
                              IM_COL32(135, 162, 140, 130));
            }
            if (shadow && growth > 0) {
                for (int i = 1; i < 6; ++i) {
                    draw->AddEllipseFilled({origin.x - scale * .025f, origin.y + 2},
                                           {float(.06 * i * scale * growth), i * .008f * scale},
                                           IM_COL32(2, 12, 10, 40));
                }
            }
        }
    }
    void obstacle(const veg::Obstacle& o, bool behind) const {
        const auto a = at({o.left, o.top}), b = at({o.right, o.bottom});
        const bool path = o.reason == veg::Status::ReservedPath;
        auto fill = path ? IM_COL32(169, 89, 61, 100) : IM_COL32(69, 88, 89, behind ? 48 : 255);
        draw->AddRectFilled(a, b, fill);
        draw->PushClipRect(a, b, true);
        const auto lo = draw->GetClipRectMin(), hi = draw->GetClipRectMax();
        if (lo.x < hi.x && lo.y < hi.y) {
            float d = hi.y - lo.y;
            for (float x = lo.x - d; x < hi.x; x += 12) {
                draw->AddLine({x, hi.y}, {x + d, lo.y}, IM_COL32(152, 183, 181, behind ? 17 : 42));
            }
        }
        draw->PopClipRect();
        draw->AddRect(a, b, IM_COL32(162, 186, 184, behind ? 60 : 190));
    }
    void ruler() const {
        auto head = at({-.45, 1.63});
        draw->AddCircleFilled(head, .115f * scale, IM_COL32(199, 216, 208, 75));
        auto limb = [&](Vec2 a, Vec2 b, float w) {
            draw->AddLine(at(a), at(b), IM_COL32(199, 216, 208, 75), scale * w);
        };
        limb({-.45, 1.50}, {-.45, .85}, .23f);
        for (double i : {-1., 1.}) {
            limb({-.45 + i * .07, .90}, {-.45 + i * .12, 0}, .10f);
            limb({-.45 + i * .13, 1.46}, {-.45 + i * .20, .87}, .075f);
        }
    }
    void cpu(const veg::Mesh& mesh, const veg::Pose& pose) const {
        // Non-indexed triangles use one draw-list reservation per triangle to allow 16-bit index rollover.
        for (size_t i = 0; i < mesh.size(); i += 3) {
            draw->PrimReserve(3, 3);
            for (int k = 0; k < 3; ++k) {
                const auto& vertex = mesh[i + k];
                auto c = vertex.colour;
                draw->PrimVtx(at(veg::deform(vertex, pose)), ImGui::GetFontTexUvWhitePixel(),
                              ImGui::ColorConvertFloat4ToU32({c[0], c[1], c[2], 1}));
            }
        }
    }
    void overlay(const Garden& garden, const veg::Form& f, const veg::Pose& pose) const {
        if (garden.sectors) {
            for (double angle : {-f.left, f.right}) {
                const auto axis = veg::bent(f, angle);
                for (int i = 1; i < 5; ++i) {
                    draw->AddLine(at(axis[i - 1]), at(axis[i]), IM_COL32(255, 195, 100, 190), 1.5f);
                }
            }
        }
        if (garden.capsules) {
            auto capsule = [&](Vec2 a, Vec2 b, double r) {
                float size = float(r) * scale;
                auto color = IM_COL32(100, 204, 238, 70);
                draw->AddLine(at(a), at(b), color, size * 2);
                draw->AddCircle(at(a), size, color);
                draw->AddCircle(at(b), size, color);
            };
            for (int i = 0; i < 4; ++i) {
                capsule(f.axis[i], f.axis[i + 1], f.radius);
            }
            draw->AddCircle(at(f.axis[4]), float(f.flowerRadius) * scale, white);
            for (const auto& leaf : f.branches) {
                auto p = veg::point(f, f.axis, leaf.arc);
                capsule(p, p + leaf.reach, .297 * prkos::math::length(leaf.reach));
            }
        }
        if (garden.axes) {
            for (int i = 1; i < 5; ++i) {
                draw->AddLine(at(f.axis[i - 1]), at(f.axis[i]), white, 1.5f);
                draw->AddCircleFilled(at(f.axis[i]), 3, white);
            }
            for (const auto& b : f.branches) {
                draw->AddCircleFilled(at(veg::point(f, f.axis, b.arc)), 3, IM_COL32(255, 211, 113, 255));
            }
            draw->AddCircle(at(veg::point(f, f.axis, pose.clock[0])), 6, white, 16, 2);
        }
    }
};
} // namespace
Garden::Garden(SDL_GPUDevice* device, SDL_Renderer* renderer, const std::filesystem::path& assets)
    : parts(device, renderer, assets), assembly(device, renderer, assets, parts) {
    meadow.examples = assets / "vegetation";
    if (device) {
        meadow.renderer = std::make_unique<prkos::paint::FieldRenderer>(device, renderer, assets);
        for (auto& p : distant) {
            p = std::make_unique<prkos::paint::PlantPreview>(device, renderer, assets);
        }
        for (auto& p : previews) {
            p = std::make_unique<prkos::paint::PlantPreview>(device, renderer, assets);
        }
    }
}
void Garden::record(double workMs, double seconds) {
    samples.add(workMs);
    if (samples.count() == 60) {
        median = samples.percentile(.5);
        p95 = samples.percentile(.95);
        samples.clear();
    }
    const bool automatic = meadow.view.grass == veg::Grass::Automatic &&
                           meadow.view.flowerDetail == veg::FlowerDetail::Automatic;
    governor.follow({.seconds = seconds,
                     .workMs = workMs,
                     .counts = adaptive && meadow.enabled && automatic && seconds > 0 && seconds < .25});
    meadow.view.economical = adaptive && automatic && governor.value(0) > 0;
}
void Garden::draw(Studio& studio, float width, float height) {
    if (uploaded != studio.revision) {
        for (int i = 0; i < 4; ++i) {
            if (previews[i] && !studio.plants[i].mesh.empty()) {
                previews[i]->upload(studio.plants[i].mesh);
                distant[i]->upload(studio.plants[i].reduced);
            }
        }
        uploaded = studio.revision;
    }
    auto* list = ImGui::GetWindowDrawList();
    const auto start = ImGui::GetCursorScreenPos();
    float gap = 10;
    float w = focus ? width : (width - gap) * .5f, h = focus ? height : (height - gap) * .5f;
    if (w < 60 || h < 90) {
        return;
    }
    float size = float(std::max(1.48, studio.species.height + studio.species.flowerRadius + .07));
    if (reference) {
        size = std::max(size, 1.80f);
    }
    const float fit = std::min((h - 80) / size, (w - 54) / (size * 1.52f));
    if (!camera.placed) {
        camera.centre = {0, -(h * .5 - 37) / fit};
        camera.placed = true;
    }
    if (bloom) {
        if (auto* f = studio.plants[studio.selected].selection.best()) {
            auto pose = veg::animate(*f, studio.frame);
            const auto& end = pose.joints.back();
            camera.centre = {end[0] + end[2], -end[1] - end[3]};
            camera.zoom = std::clamp(float(std::min(w, h) * .43 / (fit * f->flowerRadius)), .1f, 512.f);
        }
        bloom = false;
    }
    auto& io = ImGui::GetIO();
    const float scale = camera.zoom * fit;
    const auto centre = camera.centre;
    bool toggleFocus = false;
    for (int i = 0; i < 4; ++i) {
        if (focus && i != studio.selected) {
            continue;
        }
        const auto& p = studio.plants[i];
        ImVec2 a = focus ? start : ImVec2{start.x + (i % 2) * (w + gap), start.y + (i / 2) * (h + gap)};
        ImVec2 b{a.x + w, a.y + h};
        ImGui::SetCursorScreenPos(a);
        ImGui::PushID(i);
        if (ImGui::InvisibleButton("plot", {w, h})) {
            studio.selected = i;
        }
        const bool hover = ImGui::IsItemHovered();
        if (hover && ImGui::IsMouseDoubleClicked(0)) {
            studio.selected = i;
            toggleFocus = true;
        }
        if ((hover && io.MouseWheel) || (ImGui::IsItemActive() && ImGui::IsMouseDragging(0))) {
            const auto delta = ImGui::IsMouseDragging(0) ? io.MouseDelta : ImVec2{};
            camera.move(int(w), int(h), fit, {io.MousePos.x - a.x, io.MousePos.y - a.y},
                        hover ? io.MouseWheel : 0, {delta.x, delta.y}, .1, 512);
        }
        auto frame = studio.frame;
        if (hover && ImGui::GetIO().MouseDown[1]) {
            frame.contact =
                std::clamp((centre.x + (io.MousePos.x - a.x - w * .5) / scale) * 3 * fit / w, -1., 1.);
        }
        ImGui::PopID();
        list->PushClipRect(a, b, true);
        const Plot plot{
            list, {a.x + w * .5f - float(centre.x) * scale, a.y + h * .5f - float(centre.y) * scale}, scale};
        const auto* form = p.selection.best();
        plot.background(a, b, grid, studio.support, shadow && form, frame.growth);
        for (const auto& o : p.habitat.obstacles) {
            plot.obstacle(o, std::abs(o.z) > o.halfDepth + (form ? form->radius : p.species.radius));
        }
        if (reference) {
            plot.ruler();
        }
        char label[120];
        if (form) {
            auto pose = veg::animate(*form, frame);
            const auto pixels = (form->axis.back().y + form->flowerRadius) * scale;
            simple[i] = detail == 2 || (detail == 0 && pixels < (simple[i] ? 88 : 72));
            const auto& mesh = simple[i] ? p.reduced : p.mesh;
            if (auto& gpu = simple[i] ? distant[i] : previews[i]) {
                auto* texture = gpu->draw(pose, int(w * 2), int(h * 2), (plot.origin.x - a.x) * 2,
                                          (plot.origin.y - a.y) * 2, scale * 2);
                list->AddImage(reinterpret_cast<ImTextureID>(texture), a, b);
            } else {
                plot.cpu(mesh, pose);
            }
            plot.overlay(*this, *form, pose);
            std::snprintf(label, sizeof(label), "%s   /   %s   /   %zu tri", veg::name(form->shape),
                          simple[i] ? "Reduced" : "Full", mesh.size() / 3);
        } else {
            std::snprintf(label, sizeof(label), "%s", veg::name(p.selection.status));
        }
        const float badge = ImGui::CalcTextSize(label).x;
        list->AddRectFilled({b.x - badge - 30, a.y + 10}, {b.x - 10, a.y + 36}, IM_COL32(12, 26, 27, 206), 6);
        list->AddText({b.x - badge - 20, a.y + 15}, form ? accent : IM_COL32(255, 149, 119, 255), label);
        if (studio.mode == Mode::Forms) {
            std::snprintf(label, sizeof(label), "Form %c", 'A' + i);
        } else if (studio.mode == Mode::Seeds) {
            std::snprintf(label, sizeof(label), "Seed %u", p.species.seed);
        } else {
            std::snprintf(label, sizeof(label), "%c    %s", 'A' + i, habitats[i]);
        }
        list->AddText({a.x + 14, a.y + 15}, white, label);
        if (form) {
            std::snprintf(label, sizeof(label), "%.2f m     /     %d leaves", form->axis.back().y,
                          int(form->branches.size()));
            list->AddText({a.x + 14, b.y - 23}, muted, label);
            std::snprintf(label, sizeof(label), "L %.1f°    R %.1f°", form->left / veg::degree,
                          form->right / veg::degree);
            list->AddText({b.x - 14 - ImGui::CalcTextSize(label).x, b.y - 23}, muted, label);
        }
        list->AddRect(a, b,
                      studio.selected == i ? accent
                      : hover              ? muted
                                           : IM_COL32(74, 94, 91, 255),
                      4, 0, studio.selected == i ? 2 : 1);
        list->PopClipRect();
    }
    if (toggleFocus) {
        focus = !focus;
        camera = {};
    }
    ImGui::SetCursorScreenPos(start);
    ImGui::Dummy({width, height});
}
} // namespace nursery
