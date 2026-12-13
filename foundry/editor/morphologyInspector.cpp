#include "levelEditor.hpp"
#include "riot/core/localSeed.hpp"
#include "ui/workspaceControls.hpp"
#include <cmath>
#include <imgui.h>

namespace foundry {
namespace {
using Scope = EditSession::MorphologyScope;
constexpr std::array labels{"Complexity",  "Elegance",  "Roundness",          "Massiveness",
                            "Perforation", "Asymmetry", "Connection freedom", "Guide adherence"};
constexpr std::array hints{
    "Allow more shared branches and surviving piers where the rock has room.",
    "Extend curved transitions through the waist and taper the neck of a ledge.",
    "Set shoulder and bank turning radii. With guide slack, also round corners of the physical walk.",
    "Widen rooted connections and favour a continuous bank where there is enough bearing.",
    "Vary the size and spacing of erosion openings in deep rock. Protected passages keep their clearance.",
    "Shift bearings and arch crowns toward one flank within the available contact.",
    "Allow more distant siblings and narrower overlaps to compete for a grounded connection.",
    "At one, use the exact authored vertices. Lower values permit bounded crest curvature while keeping both "
    "ends fixed."};
} // namespace
void LevelEditor::clearMorphologyPreview() {
    if (morphologyPreview) {
        morphologyPreview.reset();
        sceneRevision.reset();
        dirtyCanvas = true;
    }
    morphologyDraft.reset();
    morphologyPreviewPending = false;
}
void LevelEditor::inspectMorphology() {
    const auto& doc = session.document();
    if (!doc.versions.contextualGeology) {
        ImGui::TextWrapped("This level uses the original geological planner.");
        if (button("Upgrade geology",
                   "Upgrade the whole level to contextual geological composition in one undoable edit.")) {
            session.setGeology(doc.geological, doc.bedrockY, true);
        }
        return;
    }
    const auto settings = doc.settings.find(selected);
    const bool grounded =
        session.geology().walkProfile(selected) && !session.geology().rejections().contains(selected);
    const bool locked = settings != doc.settings.end() && settings->second.formationLocked;
    auto scopeButton = [&](const char* name, Scope scope, const char* hint) {
        if (ImGui::RadioButton(name, morphologyScope == scope)) {
            clearMorphologyPreview();
            morphologyScope = scope;
        }
        traceItem(name);
        tip(hint);
    };
    scopeButton("Document", Scope::Document, "Set defaults for geological walks that inherit morphology.");
    scopeButton("Surface brush", Scope::Brush, "Store settings for future geological strokes in this level.");
    ImGui::BeginDisabled(!grounded);
    scopeButton("Selected formation", Scope::Formation,
                grounded ? "Edit all walks carried by the selected mass together."
                         : "Select a grounded geological walk first.");
    ImGui::EndDisabled();
    if (morphologyRevision != session.currentRevision() || morphologyOwner != selected) {
        clearMorphologyPreview();
        morphologyRevision = session.currentRevision();
        morphologyOwner = selected;
    }
    if (morphologyScope == Scope::Formation && !grounded) {
        ImGui::TextWrapped("Select a grounded geological walk.");
        return;
    }
    const auto& local = morphologyScope == Scope::Document ? doc.morphology
                        : morphologyScope == Scope::Brush  ? doc.brushMorphology
                        : settings == doc.settings.end()   ? std::optional<riot::TerrainMorphology>{}
                                                           : settings->second.morphology;
    const auto effective = (morphologyScope == Scope::Formation && settings != doc.settings.end()
                                ? settings->second.effectiveMorphology(doc.morphology)
                                : local)
                               .value_or(morphologyScope == Scope::Formation && locked
                                             ? riot::TerrainMorphology{}
                                             : doc.morphology.value_or(riot::TerrainMorphology{}));
    auto choice = morphologyDraft.value_or(effective);
    value("Source", local                                           ? "Explicit preferences"
                    : morphologyScope == Scope::Formation && locked ? "Locked defaults"
                    : morphologyScope == Scope::Document            ? "Reference defaults"
                                                                    : "Inherited from document");
    value("Interpretation", std::to_string(choice.interpretation));
    if (morphologyScope == Scope::Formation) {
        bool pin = locked;
        if (ImGui::Checkbox("Lock selected formation", &pin)) {
            clearMorphologyPreview();
            session.lockFormation(selected, pin);
            return;
        }
        traceItem("Lock selected formation");
        tip("Keep this mass and its current bearing through subsequent edits. Clear to allow reshaping.");
    }
    const bool editable = morphologyScope != Scope::Formation || !locked;
    ImGui::BeginDisabled(!editable);
    const bool open = ImGui::CollapsingHeader("Morphology sliders", ImGuiTreeNodeFlags_DefaultOpen);
    tip("Expand the eight normalized geometric preferences. Drag to preview, release to commit one edit.");
    bool release = false;
    if (open) {
        for (size_t i = 0; i < labels.size(); ++i) {
            const auto field = riot::morphologyAxes[i].value;
            float v = static_cast<float>(choice.*field);
            if (ImGui::SliderFloat(labels[i], &v, 0.f, 1.f, "%.2f", ImGuiSliderFlags_AlwaysClamp)) {
                choice.*field = v;
                morphologyDraft = choice;
                morphologyPreviewPending = true;
            }
            release |= ImGui::IsItemDeactivatedAfterEdit();
            traceItem(labels[i]);
            tip(editable ? hints[i] : "Unlock the selected formation to edit its preferences.");
        }
    }
    auto commit = [&](std::optional<riot::TerrainMorphology> next, int step = 0) {
        std::optional<EditSession::MorphologyPreview> ready;
        if (!step && next == previewedMorphology && morphologyPreview &&
            morphologyPreview->validFor(session)) {
            ready = std::move(morphologyPreview);
        }
        clearMorphologyPreview();
        const auto start = SDL_GetTicksNS();
        // Search adjacent seed interpretations in stable order. Every candidate is
        // fitted against the committed scene, so failed attempts never enter history.
        for (int attempt = 0; attempt < (step ? 24 : 1); ++attempt) {
            if (step) {
                next->interpretation += step;
            }
            try {
                auto candidate =
                    ready ? std::move(*ready) : session.previewMorphology(morphologyScope, selected, next);
                if (step && morphologyScope != Scope::Brush && !candidate.measurements().generated &&
                    !session.geology().surfaces().empty()) {
                    continue;
                }
                editStart = start;
                session.commitMorphology(std::move(candidate));
                editName = "terrain-morphology";
                message = "Terrain morphology updated.";
                return true;
            } catch (const std::invalid_argument& error) {
                message = error.what();
            }
        }
        if (step) {
            message = "No valid alternative in the next 24 interpretations.";
        }
        return false;
    };
    if (release && morphologyDraft) {
        commit(choice);
    } else if (morphologyPreviewPending && SDL_GetTicks() >= nextMorphologyPreview) {
        morphologyPreviewPending = false;
        nextMorphologyPreview = SDL_GetTicks() + 60;
        try {
            morphologyPreview = session.previewMorphology(morphologyScope, selected, choice);
            previewedMorphology = choice;
            sceneRevision.reset();
            dirtyCanvas = true;
        } catch (const std::invalid_argument& error) {
            message = error.what();
        }
    }
    if (button("Auto", "Inherit document preferences. At document scope restore the reference defaults.")) {
        commit(std::nullopt);
    }
    ImGui::SameLine();
    if (button("Reset to defaults",
               "Copy the reference defaults into this scope and return to interpretation zero.")) {
        commit(riot::TerrainMorphology{});
    }
    if (button("Randomize morphology",
               "Choose reproducible geometric preferences from the current settings and seed.")) {
        auto seed = doc.authored.seed;
        for (const auto axis : riot::morphologyAxes) {
            seed = riot::localSeed(seed, {std::int64_t(std::lround(choice.*axis.value * 1000.))});
        }
        for (int trial = 0; trial < 12; ++trial) {
            for (const auto axis : riot::morphologyAxes) {
                seed = seed * 1664525u + 1013904223u;
                choice.*axis.value = double(seed >> 8) / 16777215.;
            }
            if (commit(choice)) {
                break;
            }
        }
    }
    if (button("Previous interpretation", "Search backwards for a valid fit with these preferences. Brush "
                                          "choices are fitted on the next stroke.")) {
        commit(choice, -1);
    }
    if (button("Next interpretation", "Search forwards for a valid fit with these preferences. Brush choices "
                                      "are fitted on the next stroke.")) {
        commit(choice, 1);
    }
    if (button("Regenerate", "Fit another seeded interpretation while preserving every slider value.")) {
        commit(choice, 1);
    }
    ImGui::EndDisabled();
}
} // namespace foundry
