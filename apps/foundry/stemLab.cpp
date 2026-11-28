#include "stemLab.hpp"
#include "riot/levelDocument.hpp"
#include "riot/walkContact.hpp"
#include "workspaceControls.hpp"
#include <algorithm>
#include <imgui.h>
#include <numeric>

namespace foundry {
namespace {
constexpr std::array methods{"Independent contours", "Constrained width", "Root blend"};
constexpr std::array hints{"Fit each outer flank through a lip, waist and verified root.",
                           "Sweep asymmetric widths around an inclined planning axis.",
                           "Adapt the lower flank to the local receiver over a bounded interval."};
} // namespace
StemLab::StemLab(const TerrainOptions& initial, SDL_Window* window, SDL_Renderer* renderer)
    : options(initial), input(riot::terrain::StemInput::load(initial.file)), ui(window, renderer),
      diagnostics(initial.view == TerrainView::Diagnostics) {
    if (options.stemSeed) {
        input.seed = *options.stemSeed;
    }
    // Only the surveyed ground goes to the retained N7 bank generator. The elevated
    // formation is one G2 contour and contributes no new authored walking segments.
    bank.update({{{input.ground.id, riot::terrain::Role::Ground, input.ground.points}}, input.reservations},
                riot::terrain::Style::Compact, input.seed);
    rebuild();
}
void StemLab::rebuild() {
    rock = &cache.update(input, options.stemMethod);
}
void StemLab::fit(riot::Camera& camera, const riot::Viewport& view) const {
    camera.zoom = 1;
    if (options.widthM > 0) {
        camera.center = options.center;
        camera.zoom = view.pixelWidth / (camera.pixelsPerMeter(view) * options.widthM);
        return;
    }
    double left = input.platform.points.front().x, right = left, top = input.platform.points.front().y,
           bottom = top;
    for (const auto& points : {&input.platform.points, &rock->outline}) {
        for (auto p : *points) {
            left = std::min(left, p.x);
            right = std::max(right, p.x);
            top = std::min(top, p.y);
            bottom = std::max(bottom, p.y);
        }
    }
    camera.center = {std::midpoint(left, right), std::midpoint(top, bottom)};
    camera.zoom = std::min(view.pixelWidth * .64 / std::max(1., right - left),
                           view.pixelHeight * .67 / std::max(1., bottom - top + 1.75)) /
                  camera.pixelsPerMeter(view);
}
bool StemLab::event(const SDL_Event& event, riot::Camera& camera, const riot::Viewport& view) {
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
        if (event.key.key >= SDLK_1 && event.key.key <= SDLK_3) {
            options.stemMethod = static_cast<riot::terrain::StemMethod>(event.key.key - SDLK_1);
            rebuild();
            return true;
        }
    }
    return ImGui::GetIO().WantCaptureMouse &&
           (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN || event.type == SDL_EVENT_MOUSE_WHEEL);
}
void StemLab::draw(Graphics& graphics, riot::Camera& camera, const riot::Viewport& view, float scale,
                   bool capture) {
    auto* renderer = graphics.drawTarget();
    ui.begin(float(view.pixelWidth) / view.windowWidth, scale);
    const bool grounded = bank.collision().at(input.ground.id).grounded;
    if (capture && (!grounded || !rock->diagnostic.empty())) {
        throw std::runtime_error(grounded ? rock->diagnostic : "The receiver has no grounded section.");
    }
    if (!capture) {
        ImGui::SetNextWindowPos({12, 12}, ImGuiCond_Always);
        ImGui::Begin("Geological stems", nullptr,
                     ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings);
        if (ImGui::BeginCombo("Construction", methods.at(size_t(options.stemMethod)))) {
            for (size_t i = 0; i < methods.size(); ++i) {
                if (option(methods[i], hints[i], i == size_t(options.stemMethod))) {
                    options.stemMethod = static_cast<riot::terrain::StemMethod>(i);
                    rebuild();
                }
            }
            ImGui::EndCombo();
        }
        tip("Compare three contours using the same authored walk and receiver. Keys 1 to 3.");
        ImGui::Checkbox("Diagnostics", &diagnostics);
        tip("Show authored walks, waist and root contacts in world coordinates.");
        ImGui::SameLine();
        ImGui::Checkbox("Isolate stem", &options.stemOnly);
        tip("Hide the surrounding bank to inspect the entire contour.");
        ImGui::Checkbox("Scale proxy", &options.proxy);
        tip("Stand a 1.75 m proxy on the centre of the authored cap.");
        ImGui::SameLine();
        if (button("Fit", "Frame this stem. Home restores this view.")) {
            fit(camera, view);
        }
        ImGui::SameLine();
        if (button("Why?", "Show the actual owners, measured neck and root evidence. F1 toggles.")) {
            why = !why;
        }
        if (why || !rock->diagnostic.empty() || !grounded) {
            ImGui::Text("Walk: %s   Receiver: %s", riot::idText(input.platform.id).c_str(),
                        riot::idText(input.ground.id).c_str());
            if (!rock->diagnostic.empty() || !grounded) {
                ImGui::TextWrapped("%s", grounded ? rock->diagnostic.c_str()
                                                  : "The receiver has no grounded section.");
            } else {
                ImGui::Text("Neck span %.3f m   Root interval %.3f m", rock->neck[1].x - rock->neck[0].x,
                            input.rootWidthM);
            }
        }
        ImGui::End();
    }
    SDL_SetRenderDrawColor(renderer, 33, 39, 42, 255);
    checkSdl(SDL_RenderClear(renderer), "Clear stem canvas");
    vertices.clear();
    if (!options.stemOnly) {
        for (const auto& [key, section] : bank.sections()) {
            projectTerrain(*section, camera, view, false, vertices);
        }
        // Neutralize the old bank's backed recess tint so both contacting surfaces share one solid colour.
        for (auto& vertex : vertices) {
            vertex.color = {.73f, .69f, .62f, 1};
        }
    }
    if (grounded) {
        for (const auto& triangle : rock->triangles) {
            for (auto point : triangle) {
                auto p = camera.project(point, view);
                vertices.push_back({{float(p.x), float(p.y)}, {.73f, .69f, .62f, 1}, {}});
            }
        }
    }
    if (!vertices.empty()) {
        checkSdl(SDL_RenderGeometry(renderer, nullptr, vertices.data(), int(vertices.size()), nullptr, 0),
                 "Draw stem silhouette");
    }
    auto line = [&](riot::WorldPoint a, riot::WorldPoint b) {
        auto p = camera.project(a, view), q = camera.project(b, view);
        SDL_RenderLine(renderer, float(p.x), float(p.y), float(q.x), float(q.y));
    };
    auto landmark = [&](riot::WorldPoint point) {
        const auto p = camera.project(point, view);
        const float radius = 3.f * scale;
        const SDL_FRect square{float(p.x) - radius, float(p.y) - radius, 2 * radius, 2 * radius};
        SDL_RenderFillRect(renderer, &square);
    };
    if (diagnostics) {
        SDL_SetRenderDrawColor(renderer, 255, 194, 96, 255);
        for (const auto* path : {&input.platform.points, &input.ground.points}) {
            for (size_t i = 1; i < path->size(); ++i) {
                line((*path)[i - 1], (*path)[i]);
            }
        }
        if (grounded && rock->diagnostic.empty()) {
            SDL_SetRenderDrawColor(renderer, 98, 208, 223, 255);
            line(rock->neck[0], rock->neck[1]);
            for (auto p : rock->neck) {
                landmark(p);
            }
            SDL_SetRenderDrawColor(renderer, 222, 123, 158, 255);
            // Trace the actual occupied receiver interval, including surveyed
            // corners between the two toes, in either authored direction.
            const bool increasing = input.ground.points.front().x < input.ground.points.back().x;
            auto previous = rock->root[increasing ? 0 : 1];
            for (auto point : input.ground.points) {
                if (point.x > rock->root[0].x && point.x < rock->root[1].x) {
                    line(previous, point);
                    previous = point;
                }
            }
            line(previous, rock->root[increasing ? 1 : 0]);
            for (auto p : rock->root) {
                landmark(p);
            }
        }
    }
    if (options.proxy && grounded && rock->diagnostic.empty()) {
        auto x = std::midpoint(input.platform.points.front().x, input.platform.points.back().x);
        if (auto contact = riot::walkContact(input.platform.points, x)) {
            drawScaleProxy(renderer, camera, view, contact->point);
        }
    }
    ui.finish();
}
} // namespace foundry
