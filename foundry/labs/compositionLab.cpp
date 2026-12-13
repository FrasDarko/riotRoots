#include "compositionLab.hpp"
#include "riot/level/levelDocument.hpp"
#include "ui/workspaceControls.hpp"
#include <imgui.h>

namespace foundry {
CompositionLab::CompositionLab(const TerrainOptions& options, SDL_Window* window, SDL_Renderer* renderer)
    : input(riot::legacyTerrain::CompositionInput::load(options.file, &framing)), ui(window, renderer),
      diagnostic(options.view == TerrainView::Diagnostics) {
    if (options.widthM > 0) {
        framing = {options.center.x, options.center.y, options.widthM};
    }
    if (options.stemSeed) {
        input.seed = *options.stemSeed;
    }
    geology.update(input);
}
void CompositionLab::fit(riot::Camera& camera, const riot::Viewport& view) const {
    camera.zoom = 1;
    camera.center = {framing[0], framing[1]};
    camera.zoom = view.pixelWidth / (camera.pixelsPerMeter(view) * framing[2]);
}
bool CompositionLab::event(const SDL_Event& event, riot::Camera& camera, const riot::Viewport& view) {
    ui.process(event);
    if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat) {
        if (event.key.key == SDLK_F1) {
            why = !why;
            return true;
        }
        if (event.key.key == SDLK_HOME) {
            fit(camera, view);
            return true;
        }
    }
    return ImGui::GetIO().WantCaptureMouse &&
           (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN || event.type == SDL_EVENT_MOUSE_WHEEL);
}
void CompositionLab::draw(Graphics& graphics, riot::Camera& camera, const riot::Viewport& view, float scale,
                          bool capture) {
    ui.begin(float(view.pixelWidth) / view.windowWidth, scale);
    if (!capture) {
        ImGui::SetNextWindowPos({12, 12}, ImGuiCond_Always);
        ImGui::Begin("Geological composition", nullptr,
                     ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings);
        ImGui::Checkbox("Diagnostics", &diagnostic);
        tip("Show authored walks in amber and protected spaces in blue.");
        ImGui::SameLine();
        if (button("Fit", "Restore the study camera. Home also fits the study.")) {
            fit(camera, view);
        }
        ImGui::SameLine();
        if (button(
                "Why?",
                "Inspect the actual support and opening counts for each rock owner. F1 toggles this view.")) {
            why = !why;
        }
        if (why) {
            for (const auto& part : input.parts) {
                ImGui::Text("%s on %s", riot::idText(part.id).c_str(), riot::idText(part.receiver).c_str());
                ImGui::Text("  %zu walks, %zu mouths, %zu enclosed openings", part.walks.size(),
                            part.mouths.size(), geology.surfaces().at(part.id)->holes.size());
            }
        }
        ImGui::End();
    }
    auto* renderer = graphics.drawTarget();
    SDL_SetRenderDrawColor(renderer, 33, 39, 42, 255);
    checkSdl(SDL_RenderClear(renderer), "Clear composition canvas");
    vertices.clear();
    for (const auto& [id, surface] : geology.surfaces()) {
        const auto& b = surface->bounds;
        const auto tl = camera.project({b.left, b.top}, view), br = camera.project({b.right, b.bottom}, view);
        if (br.x < 0 || br.y < 0 || tl.x > view.pixelWidth || tl.y > view.pixelHeight) {
            continue;
        }
        projectRock(surface->triangles, camera, view, vertices);
    }
    if (!vertices.empty()) {
        checkSdl(SDL_RenderGeometry(renderer, nullptr, vertices.data(), int(vertices.size()), nullptr, 0),
                 "Draw composition silhouette");
    }
    if (diagnostic) {
        auto line = [&](riot::WorldPoint a, riot::WorldPoint b) {
            const auto p = camera.project(a, view), q = camera.project(b, view);
            SDL_RenderLine(renderer, float(p.x), float(p.y), float(q.x), float(q.y));
        };
        SDL_SetRenderDrawColor(renderer, 255, 191, 80, 255);
        for (const auto& walk : input.walks) {
            for (size_t i = 1; i < walk.points.size(); ++i) {
                line(walk.points[i - 1], walk.points[i]);
            }
        }
        SDL_SetRenderDrawColor(renderer, 80, 211, 235, 255);
        for (const auto& reservation : input.reservations) {
            const auto [l, r, t, b] = reservation.bounds;
            line({l, t}, {r, t});
            line({r, t}, {r, b});
            line({r, b}, {l, b});
            line({l, b}, {l, t});
        }
    }
    ui.finish();
}
} // namespace foundry
