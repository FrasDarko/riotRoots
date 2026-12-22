#include "view/assembly.hpp"
#include <algorithm>
#include <cmath>
#include <imgui.h>

namespace nursery {
namespace {
using Kind = veg::OrganKind;
using Vec = veg::Vec2;
} // namespace
const veg::Organ* AssemblyEditor::render3D(int w, int h, double scale, const veg::Pose& pose, Vec mouse) {
    auto& painter = library.models();
    prkos::paint::FlowerBatch batch;
    model3D.begin(scale);
    const auto* result = model3D.append(
        batch, draft, plant, motion, pose,
        {w, h, scale, {camera.centre.x, camera.centre.y}, {}, 1, lod, low, picking, selection, mouse});
    model3D.finish();
    auto& scene = batch.scene;
    if (!target || target->w != w || target->h != h) {
        target.reset(SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET, w, h));
        if (!target) {
            throw std::runtime_error(SDL_GetError());
        }
    }
    auto* previous = SDL_GetRenderTarget(renderer);
    if (!SDL_SetRenderTarget(renderer, target.get())) {
        throw std::runtime_error(SDL_GetError());
    }
    try {
        SDL_SetRenderDrawColor(renderer, 24, 44, 44, 255);
        SDL_RenderClear(renderer);
        prkos::Viewport viewport{w, h, w, h};
        prkos::Camera cam{camera.centre, 1};
        cam.zoom = scale / cam.pixelsPerMeter(viewport);
        if (!scene.empty()) {
            painter.drawModels(scene, cam, viewport,
                               {.towardsSun = {-.42f, -.5f, .76f}, .ambient = .46f, .sun = sun, .rise = 0});
        }
    } catch (...) {
        SDL_SetRenderTarget(renderer, previous);
        throw;
    }
    if (!SDL_SetRenderTarget(renderer, previous)) {
        throw std::runtime_error(SDL_GetError());
    }
    return result;
}
bool AssemblyEditor::modifiers(const veg::Organ& n, veg::Blueprint& next, veg::Adjustment& e) {
    ImGui::SetNextItemWidth(-81);
    ImGui::SliderFloat("Sun", &sun, 0, 1.5f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
    const bool petal = n.kind == Kind::Petal || n.kind == Kind::Head;
    if (!petal && n.kind != Kind::Leaf) {
        return false;
    }
    bool changed = false;
    auto& common = petal ? next.petals : next.leaves;
    ImGui::SeparatorText("Surface");
    if (n.kind != Kind::Head) {
        bool unique = bool(e.surface);
        if (ImGui::Checkbox("Local surface", &unique)) {
            if (unique) {
                e.surface = common;
            } else {
                e.surface.reset();
            }
            changed = true;
        }
    }
    auto& r = e.surface ? *e.surface : common;
    ImGui::TextColored({.69f, .9f, .59f, 1}, "%s",
                       e.surface ? "This part"
                       : petal   ? "Shared by petals"
                                 : "Shared by leaves");
    ImGui::SetNextItemWidth(-81);
    if (ImGui::BeginCombo("Material", r.material.c_str())) {
        for (auto& material : library.materials) {
            if (ImGui::Selectable(material.id.c_str(), material.id == r.material)) {
                r.material = material.id;
                changed = true;
            }
        }
        ImGui::EndCombo();
    }
    ImGui::SetNextItemWidth(-81);
    changed |= ImGui::SliderFloat("Gradient", &r.gradient, 0, 1, "%.2f", ImGuiSliderFlags_AlwaysClamp);
    ImGui::SetNextItemWidth(-81);
    changed |= ImGui::SliderFloat("Texture", &r.grain, 0, 1, "%.2f", ImGuiSliderFlags_AlwaysClamp);
    ImGui::SetNextItemWidth(-81);
    if (ImGui::BeginCombo("Surface type", r.geometry.c_str())) {
        for (auto& entry : library.library.entries()) {
            if (ImGui::Selectable(entry.id.c_str(), entry.id == r.geometry)) {
                r.geometry = entry.id;
                changed = true;
            }
        }
        ImGui::EndCombo();
    }
    changed |= splineControls(r);
    changed |= pigmentControls(r);
    auto slide = [&](const char* name, double& val, double a, double b) {
        ImGui::SetNextItemWidth(-86);
        changed |= ImGui::SliderScalar(name, ImGuiDataType_Double, &val, &a, &b, "%.2f",
                                       ImGuiSliderFlags_AlwaysClamp);
    };
    if (ImGui::CollapsingHeader("Profile")) {
        slide("Base", r.widths[0], .05, 1.8);
        slide("Middle", r.widths[1], .05, 1.8);
        slide("Tip", r.widths[2], .05, 1.8);
        slide("Radius", r.radius, .02, .7);
        slide("Smoothing", r.crease, 0, 180);
    }
    using M = build::Modifier;
    ImGui::SeparatorText("Modifier order");
    constexpr const char* names[] = {"Depth", "Twist", "Bend", "Ruffle", "Lobes"};
    for (size_t i = 0; i < r.order.size(); ++i) {
        auto op = r.order[i];
        ImGui::PushID(int(i));
        ImGui::Text("%zu   %s", i + 1, names[int(op)]);
        ImGui::SameLine(112);
        ImGui::BeginDisabled(!i);
        if (ImGui::SmallButton("Up")) {
            std::swap(r.order[i], r.order[i - 1]);
            changed = true;
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::SmallButton("Remove")) {
            r.order.erase(r.order.begin() + i);
            changed = true;
            ImGui::PopID();
            break;
        }
        if (op == M::Depth) {
            slide("Ratio", r.depth, .05, 1);
        }
        if (op == M::Bend) {
            slide("Offset", r.bend, -.7, .7);
        }
        if (op == M::Twist) {
            slide("Degrees", r.twist, -180, 180);
        }
        if (op == M::Ruffle) {
            changed |= ruffleControls(r.ruffle);
        }
        if (op == M::Lobes) {
            changed |= lobeControls(r.lobes);
        }
        ImGui::PopID();
    }
    for (auto op : {M::Depth, M::Twist, M::Bend, M::Ruffle, M::Lobes}) {
        if (std::ranges::find(r.order, op) == r.order.end() &&
            ImGui::Button((std::string("Add ") + names[int(op)]).c_str())) {
            if (op == M::Lobes) {
                r.order.insert(r.order.begin(), op);
            } else {
                r.order.push_back(op);
            }
            changed = true;
        }
    }
    if (ImGui::Button("Use Library shape", {-1, 0})) {
        r = library.recipe;
        changed = true;
    }
    if (ImGui::Button("Reset surface", {-1, 0})) {
        r = petal ? veg::Blueprint{}.petals : veg::Blueprint{}.leaves;
        changed = true;
    }
    return changed;
}
} // namespace nursery
