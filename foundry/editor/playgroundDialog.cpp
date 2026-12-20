/// @file
/// @brief Tools, Generate Playground: the dialog that makes a new level to a movement profile's measures.
#include "levelEditor.hpp"
#include "ui/workspaceControls.hpp"

#include <algorithm>
#include <cmath>
#include <imgui.h>

namespace foundry {
namespace {
constexpr ImVec4 warning{.95f, .62f, .45f, 1};
constexpr const char* title = "Generate Playground";

/// A share in per cent, taken over as it is typed: what comes of it is shown below.
void percentInput(const char* label, double& share, const char* hint) {
    double percent = std::round(share * 1e6) / 1e4;
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 4);
    if (ImGui::InputDouble(label, &percent, 0, 0, "%.6g")) {
        share = percent / 100;
    }
    traceItem(label);
    tip(hint);
}
} // namespace

void LevelEditor::playgroundDialog(prkos::Camera& camera) {
    if (showPlayground) {
        ImGui::OpenPopup(title);
        showPlayground = false;
    }
    const auto display = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, {.5f, .5f});
    ImGui::SetNextWindowSizeConstraints({std::min(470.f * ui.scale(), display.x - 20.f), 0},
                                        {std::min(470.f * ui.scale(), display.x - 20.f), display.y - 20.f});
    if (!ImGui::BeginPopupModal(title, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        return;
    }
    auto& options = playground.options;
    ImGui::TextUnformatted("Movement profile");
    inspectProfile();

    ImGui::SeparatorText("Zones");
    const auto infos = prkos::playground::zones();
    if (ImGui::BeginTable("zones", 2)) {
        for (const auto& info : infos) {
            ImGui::TableNextColumn();
            const std::string name(info.name);
            bool on = options.zones.contains(info.zone);
            if (ImGui::Checkbox(name.c_str(), &on)) {
                on ? void(options.zones.insert(info.zone)) : void(options.zones.erase(info.zone));
            }
            traceItem(name.c_str());
            tip(std::string(info.hint).c_str());
        }
        ImGui::EndTable();
    }
    if (button("All zones", "Choose every zone.")) {
        for (const auto& info : infos) {
            options.zones.insert(info.zone);
        }
    }
    ImGui::SameLine();
    if (button("No zones", "Choose none, to pick a few.")) {
        options.zones.clear();
    }

    ImGui::SeparatorText("Tests");
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Range %");
    ImGui::SameLine();
    const char* range =
        "Growing gaps go from this share of the measure up to the other one, a step at a time: "
        "lengths, not the odds of success. Platforms uses them all, Bridges a few.";
    percentInput("to", options.ratios.from, range);
    ImGui::SameLine();
    percentInput("step", options.ratios.to, range);
    ImGui::SameLine();
    percentInput("points", options.ratios.step, "How many per cent points a gap is wider than the last.");
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 8);
    ImGui::InputScalar("Seed", ImGuiDataType_U32, &options.seed);
    traceItem("Seed");
    tip("The same profile, choice and seed always give the same level.");
    ImGui::Checkbox("Generate visuals", &options.visuals);
    traceItem("Generate visuals");
    tip("Supports, windows and colours by the seed. What is walked on and run into is the same without.");

    ImGui::Separator();
    const PlaygroundPreview& what = playground.preview(profile.get());
    ImGui::PushTextWrapPos(0);
    if (what.problem.empty()) {
        ImGui::Text("%zu tests in %.0f m. A new level, for you to save.", what.tests, what.lengthM);
        for (const std::string& note : what.notes) {
            ImGui::TextDisabled("%s.", note.c_str());
        }
    } else {
        ImGui::TextColored(warning, "Not yet: %s.", what.problem.c_str());
    }
    ImGui::PopTextWrapPos();
    if (button("Generate", "Make the new level. Unsaved work in this one is asked about first.",
               what.problem.empty(), what.problem.c_str())) {
        ImGui::CloseCurrentPopup();
        generatePlayground(camera);
    }
    ImGui::SameLine();
    if (button("Cancel", "Close this dialog and keep the document. Escape") ||
        ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void LevelEditor::generatePlayground(prkos::Camera& camera) try {
    settleTerrain(); // a terrain edit still generating is unsaved work too
    cancelGesture();
    if (!profile.get() || !confirm("Playground")) {
        return;
    }
    editStart = SDL_GetTicksNS();
    const PlaygroundPreview what = playground.preview(profile.get());
    session.replace(playground.level(*profile.get()), false);
    file.clear();
    selected.clear();
    group.clear();
    kind = Kind::None;
    tool = Tool::Select;
    activeCurve.clear();
    pressedPoint.reset();
    fit(camera, canvasView);
    dirtyCanvas = true;
    editName = "playground";
    message = "Playground made: " + std::to_string(what.tests) + " tests in " +
              std::to_string(std::lround(what.lengthM)) + " m, from x = 0 to the right. Not saved yet.";
} catch (const std::exception& error) {
    message = std::string("No playground was made: ") + error.what();
}
} // namespace foundry
