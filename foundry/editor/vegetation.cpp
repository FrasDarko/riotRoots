#include "view/vegetation.hpp"
#include "levelEditor.hpp"
#include "ui/workspaceControls.hpp"
#include <algorithm>
#include <chrono>
#include <misc/cpp/imgui_stdlib.h>

namespace foundry {
void LevelEditor::showVegetation(bool on) {
    if (plantsShown == on) {
        return;
    }
    plantsShown = on;
    dirtyCanvas = true;
    if (!on) {
        plantsAnimating = false;
        markingClearing = false;
        clearingStart.reset();
        plants.reset();
        plantRenderer.reset();
        plantRevision.reset();
        plantError.clear();
    }
}
void LevelEditor::vegetationControls() {
    ImGui::SameLine();
    bool enabled = plantsShown;
    if (ImGui::Checkbox("Vegetation", &enabled)) {
        showVegetation(enabled);
    }
    traceItem("Vegetation");
    tip("Preview grass, flowers and moss on rock. Off at startup. This switch never edits the level. P");
    ImGui::SameLine(0, 2 * ui.scale());
    if (ImGui::ArrowButton("##plantSettings", ImGuiDir_Down)) {
        plantDraft = session.document().vegetation;
        plantNotice.clear();
        ImGui::OpenPopup("Planting");
    }
    traceItem("Vegetation settings");
    tip("Vegetation settings, Nursery library and clearings.");
    grassWindow();
    ImGui::SetNextWindowSizeConstraints({300 * ui.scale(), 0},
                                        {370 * ui.scale(), ImGui::GetIO().DisplaySize.y - 40 * ui.scale()});
    if (!ImGui::BeginPopup("Planting")) {
        return;
    }
    section("Vegetation preview");
    ImGui::BeginDisabled(!plantsShown || !plants);
    ImGui::Checkbox("Animate wind", &plantsAnimating);
    ImGui::EndDisabled();
    if (!plantError.empty()) {
        ImGui::TextWrapped("%s", plantError.c_str());
    } else if (!session.builtGround().rockWalkCount) {
        ImGui::TextDisabled("Draw walkable rock to plant it.");
    } else if (planting.valid()) {
        ImGui::TextDisabled("Preparing vegetation...");
    } else if (plants) {
        ImGui::TextDisabled("%zu cells   /   %zu blades", plants->field.cells.size(),
                            plants->field.sourceCount);
    }
    if (ImGui::Button("Meadow / Grass Patch...")) {
        showGrassEditor();
        ImGui::CloseCurrentPopup();
    }
    section("Saved with level");
    auto& settings = plantDraft;
    ImGui::Checkbox("Show in game", &settings.inGame);
    traceItem("Show in game");
    tip("Use this planting in Seed & Sprocket after saving. Foundry still opens with preview off.");
    ImGui::Checkbox("Grass", &settings.grass);
    ImGui::SameLine();
    ImGui::Checkbox("Flowers", &settings.flowers);
    ImGui::SameLine();
    ImGui::Checkbox("Moss", &settings.moss);
    ImGui::PushItemWidth(204 * ui.scale());
    auto slider = [](const char* label, double& x, double low) {
        const double high = 1;
        ImGui::SliderScalar(label, ImGuiDataType_Double, &x, &low, &high, "%.2f",
                            ImGuiSliderFlags_AlwaysClamp);
    };
    slider("Density", settings.density, 0);
    slider("Moisture", settings.moisture, 0);
    slider("Wind", settings.wind, -1);
    ImGui::InputScalar("Seed", ImGuiDataType_U32, &settings.seed);
    constexpr std::pair<const char*, const char*> choices[] = {
        {"Original flowers", ""},         {"Nursery mix", "nursery.garden.json"},
        {"Poppy", "poppy.assembly.json"}, {"Iris", "iris.assembly.json"},
        {"Tulip", "tulip.assembly.json"}, {"Daisy", "daisy.assembly.json"},
        {"Rose", "rose.assembly.json"}};
    const char* current = "Custom file";
    for (auto [label, name] : choices) {
        if (settings.library == name) {
            current = label;
        }
    }
    if (ImGui::BeginCombo("Planting", current)) {
        for (auto [label, name] : choices) {
            if (ImGui::Selectable(label, settings.library == name)) {
                settings.library = name;
                settings.flowers = true;
            }
        }
        ImGui::EndCombo();
    }
    ImGui::InputTextWithHint("Library", "Bundled flowers", &settings.library);
    tip("Enter a .assembly.json, .garden.json or .library.json file beside the level or in "
        "assets/vegetation. Leave blank for "
        "bundled species.");
    ImGui::PopItemWidth();
    ImGui::TextDisabled("%zu clearings", settings.clearings.size());
    ImGui::SameLine();
    if (button("Remove last", "Restore the last cleared area.", !settings.clearings.empty(),
               "No clearings.")) {
        settings.clearings.pop_back();
    }
    auto apply = [&] {
        try {
            settleTerrain();
            session.setVegetation(settings);
            plantRevision.reset();
            dirtyCanvas = true;
            ImGui::CloseCurrentPopup();
            return true;
        } catch (const std::exception& e) {
            plantNotice = e.what();
            return false;
        }
    };
    if (button("Apply", "Save these settings in the document. Undo with Ctrl+Z.")) {
        apply();
    }
    ImGui::SameLine();
    if (button("Clear area...",
               "Apply settings, then drag a rectangle on the level to exclude vegetation.") &&
        apply()) {
        cancelGesture();
        showVegetation(true);
        markingClearing = true;
    }
    ImGui::SameLine();
    if (button("Cancel", "Discard pending settings.")) {
        ImGui::CloseCurrentPopup();
    }
    if (!plantNotice.empty()) {
        ImGui::TextWrapped("%s", plantNotice.c_str());
    }
    ImGui::EndPopup();
}
void LevelEditor::clearingInput(const prkos::Camera& camera, prkos::PixelPoint cursor, bool hovered) {
    if (ImGui::IsKeyPressed(ImGuiKey_Escape) || ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
        markingClearing = false;
        clearingStart.reset();
        return;
    }
    ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
    auto point = camera.unproject(cursor, canvasView);
    if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        clearingStart = point;
    }
    if (!clearingStart) {
        return;
    }
    const auto a = camera.project(*clearingStart, canvasView);
    const auto& io = ImGui::GetIO();
    const float x = io.MousePos.x + float((a.x - cursor.x) * canvasView.windowWidth / canvasView.pixelWidth);
    const float y =
        io.MousePos.y + float((a.y - cursor.y) * canvasView.windowHeight / canvasView.pixelHeight);
    auto* list = ImGui::GetWindowDrawList();
    list->AddRectFilled({x, y}, io.MousePos, IM_COL32(246, 180, 92, 55));
    list->AddRect({x, y}, io.MousePos, IM_COL32(246, 180, 92, 240));
    if (ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
        auto settings = session.document().vegetation;
        auto p = *clearingStart;
        markingClearing = false;
        clearingStart.reset();
        if (std::abs(p.x - point.x) > .01 && std::abs(p.y - point.y) > .01) {
            settings.clearings.push_back({std::min(p.x, point.x), std::max(p.x, point.x),
                                          std::min(p.y, point.y), std::max(p.y, point.y)});
            session.setVegetation(settings);
        }
    }
}
void LevelEditor::updateVegetation(Graphics& graphics) {
    if (!plantsShown) {
        return;
    }
    auto revision = session.currentRevision();
    const bool current = plantRevision == revision && file == plantFile;
    if (planting.valid()) {
        if (planting.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
            return;
        }
        // A terrain edit, undo, or a switch to another file can overtake a worker.
        try {
            auto next = planting.get();
            if (current) {
                plants.emplace(std::move(next));
                if (auto* gpu = graphics.gpuDevice()) {
                    if (!plantRenderer) {
                        plantRenderer = std::make_unique<prkos::paint::VegetationRenderer>(
                            gpu, graphics.drawTarget(), prkos::platform::assetRoot());
                    }
                    plantRenderer->upload(*plants);
                }
            }
        } catch (const std::exception& e) {
            if (current) {
                plantError = e.what();
                message = plantError;
                plants.reset();
                plantsAnimating = false;
            }
        }
        dirtyCanvas = true;
    }
    if (!current) {
        plantRevision = revision;
        plantFile = file;
        plants.reset();
        plantError.clear();
        dirtyCanvas = true;
        const auto& doc = session.document();
        const auto& v = doc.vegetation;
        if (session.builtGround().walks.empty() || (!v.grass && !v.flowers && !v.moss && v.patches.empty()) ||
            v.density == 0) {
            plantsAnimating = false;
            return;
        }
        planting = std::async(std::launch::async, [settings = v, ground = session.builtGround(),
                                                   seed = doc.terrain ? doc.terrain->seed : 0u,
                                                   assets = prkos::platform::assetRoot(), level = file] {
            return prkos::paint::prepareVegetation(settings, seed, ground, assets, level);
        });
    }
    if (plantRenderer && plantRenderer->pending() && plants) {
        dirtyCanvas = true;
    }
    if (plantsAnimating && plants) {
        plantClock += ImGui::GetIO().DeltaTime;
        dirtyCanvas = true;
    }
}
void LevelEditor::drawVegetation(Graphics& graphics, const prkos::Camera& camera,
                                 const prkos::Viewport& view) {
    if (!plantsShown || !plants || terrainDraft || rockMask || buildingGesture() || dragging ||
        (appearance.view != prkos::paint::View::Lit && appearance.view != prkos::paint::View::Albedo)) {
        return;
    }
    plants->place(camera, view, plantClock);
    if (plantRenderer) {
        if (plants->view.walkSpan > 0) {
            auto* behind = plantRenderer->draw(*plants, camera, view, prkos::vegetation::Plane::Back);
            if (behind) {
                checkSdl(SDL_RenderTexture(graphics.drawTarget(), behind, nullptr, nullptr),
                         "Draw rear vegetation");
            }
        }
        auto* texture = plantRenderer->draw(*plants, camera, view);
        if (texture) {
            checkSdl(SDL_RenderTexture(graphics.drawTarget(), texture, nullptr, nullptr), "Draw vegetation");
        }
    } else {
        drawPlantOverlay(graphics.drawTarget(), *plants);
    }
}
} // namespace foundry
