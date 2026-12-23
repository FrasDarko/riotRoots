// The terrain finish edits the same draft as the rock look. Solo, comparison and coarse previews
// travel only to the painter. The level always holds the designer's full settings.
#include "levelEditor.hpp"
#include "ui/workspaceControls.hpp"

#include "prkos/procgen/terrain/finishControls.hpp"
#include <algorithm>
#include <cmath>
#include <type_traits>

namespace foundry {
using prkos::terrain::Finish;
using prkos::terrain::Process;
namespace {
bool scalar(const char* label, double& value, double low, double high) {
    ImGui::TextUnformatted(label);
    ImGui::SetNextItemWidth(-1);
    return ImGui::SliderScalar(("##" + std::string(label)).c_str(), ImGuiDataType_Double, &value, &low, &high,
                               "%.3f", ImGuiSliderFlags_AlwaysClamp);
}
bool fieldsFor(const char* label, auto& value, double low, double high, bool ordered) {
    using T = std::decay_t<decltype(value)>;
    if constexpr (std::is_same_v<T, double>) {
        return scalar(label, value, low, high);
    } else if constexpr (std::is_same_v<T, int>) {
        ImGui::TextUnformatted(label);
        ImGui::SetNextItemWidth(-1);
        return ImGui::SliderInt(("##" + std::string(label)).c_str(), &value, int(low), int(high), "%d",
                                ImGuiSliderFlags_AlwaysClamp);
    } else {
        bool changed = false;
        for (size_t i = 0; i < value.size(); i++) {
            auto title = std::string(label) + " " + std::to_string(i + 1);
            changed |= scalar(title.c_str(), value[i], ordered && i > 0 ? value[i - 1] : low,
                              ordered && i + 1 < value.size() ? value[i + 1] : high);
        }
        return changed;
    }
}
} // namespace

std::optional<Finish> LevelEditor::finishPreview(const prkos::LevelTerrain* terrain) const {
    if (!terrain || terrain->brief.unsupportedFinish) {
        return {};
    }
    if (originalRock) {
        return Finish{};
    }
    if (soloFinish == Process::Count) {
        return quickFinish;
    }
    auto settings = quickFinish.value_or(terrain->scene.finish);
    prkos::terrain::visitFinish(settings, [&](Process id, const char*, const char*, bool& enabled, auto) {
        enabled = id == soloFinish;
    });
    return settings;
}

void LevelEditor::inspectFinish(const prkos::TerrainBrief& shown) {
    section("TERRAIN DETAIL");
    if (shown.unsupportedFinish) {
        ImGui::TextWrapped("Unknown detail version. The original data will be preserved. Showing base rock.");
        return;
    }
    auto settings = shown.finish;
    ImGui::PushID("finish");
    bool changed = ImGui::Checkbox("Terrain detail", &settings.enabled);
    traceItem("Terrain detail");
    if (!settings.enabled && changed) {
        soloFinish = Process::Count;
        originalRock = false;
        rockMask.reset();
    }
    if (settings.enabled) {
        ImGui::SeparatorText("Common");
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * .48f);
        changed |= ImGui::InputScalar("Detail seed", ImGuiDataType_U32, &settings.seed);
        int quality = static_cast<int>(settings.quality);
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * .63f);
        if (ImGui::Combo("Quality", &quality, "Low (32/m)\0Balanced (64/m)\0High (128/m)\0")) {
            settings.quality = static_cast<prkos::terrain::FinishQuality>(quality);
            changed = true;
        }
        changed |= scalar("Overall strength", settings.strength, 0, 1);
        traceItem("Overall strength");
        if (ImGui::TreeNode("Material strengths")) {
            auto material = [&](const char* label, std::optional<double>& scale) {
                bool inherit = !scale;
                if (ImGui::Checkbox(label, &inherit)) {
                    if (inherit) {
                        scale.reset();
                    } else {
                        scale = 1;
                    }
                    changed = true;
                }
                if (scale) {
                    ImGui::PushID(label);
                    changed |= scalar("Multiplier", *scale, 0, 1);
                    ImGui::PopID();
                }
            };
            material("Plate inherits", settings.plateStrength);
            material("Rock inherits", settings.rockStrength);
            ImGui::TreePop();
        }
        const auto refresh = [&]() {
            paintedRevision.reset();
            dirtyCanvas = true;
        };
        if (ImGui::Checkbox("Compare original", &originalRock)) {
            refresh();
        }
        traceItem("Compare original");
        if (ImGui::SmallButton("Reset preview")) {
            soloFinish = Process::Count;
            originalRock = false;
            rockMask.reset();
            refresh();
        }
        if (quickFinish) {
            ImGui::TextColored({1, .72f, .24f, 1}, "Temporary quarter preview");
        } else if (terrainLayer && !terrainLayer->complete()) {
            ImGui::TextDisabled("Preparing tiles...");
        }
        if (originalRock) {
            ImGui::TextDisabled("Original terrain");
        } else if (soloFinish != Process::Count) {
            ImGui::TextDisabled("Solo preview");
        }
        prkos::terrain::visitFinish(
            settings, [&](Process id, const char* key, const char* label, bool& enabled, auto fields) {
                if (id == Process::Edge) {
                    ImGui::SeparatorText("Walking plate");
                }
                if (id == Process::Strata) {
                    ImGui::SeparatorText("Rock");
                }
                ImGui::PushID(key);
                changed |= ImGui::Checkbox("##enabled", &enabled);
                traceItem(label);
                ImGui::SameLine();
                const bool solo = soloFinish == id;
                if (ImGui::SmallButton(solo ? "All" : "Solo")) {
                    soloFinish = solo ? Process::Count : id;
                    originalRock = false;
                    refresh();
                }
                ImGui::SameLine();
                if (ImGui::TreeNode(label)) {
                    int index = 0;
                    bool advanced = false;
                    fields([&](const char*, const char* caption, auto& value, double low, double high,
                               bool ordered) {
                        if (index == 2) {
                            advanced = ImGui::TreeNode("Advanced");
                        }
                        if (index++ < 2 || advanced) {
                            changed |= fieldsFor(caption, value, low, high, ordered);
                        }
                    });
                    if (advanced) {
                        ImGui::TreePop();
                    }
                    ImGui::TreePop();
                }
                ImGui::PopID();
            });
        if (ImGui::TreeNode("Tile diagnostics")) {
            using prkos::terrain::paint::MaskView;
            static constexpr const char* views[]{
                "Off",          "Surface regions",  "Hardness",   "Fracture graph",
                "Runoff paths", "Detail intensity", "Depth grid", "Tile LOD"};
            static_assert(std::size(views) == size_t(MaskView::TileLevel) - size_t(MaskView::Regions) + 2);
            int view =
                rockMask && *rockMask >= MaskView::Regions ? int(*rockMask) - int(MaskView::Regions) + 1 : 0;
            ImGui::SetNextItemWidth(-1);
            if (ImGui::Combo("##Detail view", &view, views, int(std::size(views)))) {
                originalRock = false;
                if (view == 0) {
                    rockMask.reset();
                } else {
                    rockMask = MaskView(int(MaskView::Regions) + view - 1);
                }
                refresh();
            }
            const auto& stats = rockStats.finish;
            ImGui::Text("LOD %.1f px/m, %zu missing", rockStats.pixelsPerUnit * prkos::terrainUnitsPerMetre,
                        rockStats.missing);
            ImGui::Text("Textures %.1f MiB", rockStats.textureBytes / 1048576.);
            ImGui::Text("Plans %.2f MiB, %s", stats.bytes / 1048576.,
                        stats.limited  ? "limited"
                        : stats.reused ? "reused"
                                       : "rebuilt");
            ImGui::Text("Plates %zu, cracks %zu", stats.charts, stats.cracks);
            ImGui::Text("Stones %zu, flow segments %zu", stats.stones, stats.channels);
            ImGui::TreePop();
        }
    }
    ImGui::PopID();
    if (changed) {
        settleTerrain();
        draftTerrain().finish = settings;
        editingFinish = true;
        dirtyCanvas = true;
    }
    if (editingFinish) {
        if (!ImGui::IsAnyItemActive()) {
            editingFinish = false;
            quickFinish.reset();
            commitTerrain("terrain detail");
        } else if (ImGui::GetTime() - lastFinishPreview >= .12) {
            quickFinish = settings;
            quickFinish->quality = prkos::terrain::FinishQuality::Low;
            lastFinishPreview = ImGui::GetTime();
        }
    }
}
} // namespace foundry
