// The Rock look section of the inspector's Terrain tab: the style of the rock (Legacy or OchreV1), the
// parameters, palette and colours of OchreV1, and the mask views that show its numbers on the canvas.
//
// An edit changes the terrain's draft and is committed when the mouse or the key is released: one undo step,
// generated in the background like every terrain edit. The painted rock stays on screen meanwhile. The quick
// preview of the shape sliders would show nothing here, as no parameter of the look changes the outline.
#include "editor/parameterSlider.hpp"
#include "levelEditor.hpp"
#include "prkos/procgen/terrainPaint/painter.hpp"

#include <cctype>
#include <utility>

namespace foundry {
namespace {
using prkos::terrain::PaletteRole;
using prkos::terrain::paint::MaskView;

struct RoleText {
    const char *label, *hint;
};
/// By prkos::terrain::PaletteRole.
constexpr RoleText roleTexts[] = {
    {"Body", "The mass of the rock."},
    {"Light", "The bright end of the body's tone."},
    {"Shadow", "The dark of grooves and cavities."},
    {"Walkable plates", "The plates a character walks on."},
    {"Oxidation", "Stains of oxidation."},
    {"Old paint", "The old coat showing through."},
    {"Bare layer", "The fresh rock under the outer layer, where it broke away or sediment lies."},
};
static_assert(std::size(roleTexts) == prkos::terrain::paletteRoleCount);

struct MaskText {
    const char *label, *legend;
};
/// By MaskView; the fixed colours are MASK_COLOURS.
constexpr MaskText maskTexts[] = {
    {"Compactness", "White: solid rock. Black: eaten away."},
    {"Zones", "Blue: almost whole. Green: weakened. Yellow: medium. Red: eroded."},
    {"Openings", "Cyan: see-through. Pale yellow: recess. Orange: shallow. Brown: deep. Grey: no opening."},
    {"Depth", "Blind openings, white at 2 m. Cyan: see-through. Grey: no opening."},
    {"Pigment", "Red: old paint. Green: oxidation. Blue: where the outer layer is gone."},
    {"Exposure", "Red: exposed to the air. Green: wet. Blue: grooves of the layers."},
    {"Erosion", "Red: strength of the wear at the edges. Green: how far it moves the surface."},
    {"Contact", "Where buildings meet the rock. Red: broken or worn. Green: sediment. Blue: minerals."},
    {"Peeled rock",
     "Green: crumbling. Yellow: local. Red: delamination. Grey: whole rock. Black: cannot peel."},
    {"Peel distance", "Grey at the edge of peeled rock, lighter inside, within 10 cm."},
    {"Peel height", "Grey: level. Darker: deeper, black at 4 cm. Lighter: an edge that lifts."},
    {"Normals", "Where the surface faces. Red: right. Green: down. Blue: towards the viewer."},
    {"Albedo", "The colours of the rock without any light."},
    {"Surface regions", "Green plates and blue rock. Red marks protected material and pink marks edges."},
    {"Hardness", "Light areas resist erosion."},
    {"Fracture graph", "Crack coverage across the top and the front."},
    {"Runoff paths", "Brighter channels carry more water."},
    {"Detail intensity", "Combined change in colour, depth and slope."},
    {"Depth grid", "Quarter-metre grid on the painted depth. White marks face edges."},
    {"Tile LOD", "Fine tiles are redder. Pale lines mark their boundaries."},
};
static_assert(std::size(maskTexts) == size_t(MaskView::TileLevel) + 1);

std::string capitalised(std::string_view name) {
    std::string text(name);
    text[0] = char(std::toupper(static_cast<unsigned char>(text[0])));
    return text;
}
} // namespace

void LevelEditor::inspectRockLook(const prkos::TerrainBrief& shown) {
    const prkos::TerrainLook& look = shown.look;
    // An edit begins once the one before it is in the document, so that each is an undo step of its own.
    const auto edit = [&](const char* what, const auto& change) {
        settleTerrain();
        change(draftTerrain().look);
        lookEdit = what;
    };

    section("ROCK LOOK");
    const auto style = [&](const char* label, const char* hint, RockStyle chosen) {
        if (ImGui::RadioButton(label, rockStyle(look) == chosen) && rockStyle(look) != chosen) {
            edit("rock style", [&](auto& edited) { setRockStyle(edited, chosen); });
        }
        traceItem(label);
        tip(hint);
    };
    style("Legacy",
          "The look of levels from before OchreV1: the painted material, without parameters. It drops "
          "the parameters and colours of OchreV1; undo brings them back.",
          RockStyle::Legacy);
    ImGui::SameLine();
    style("OchreV1",
          "Openings by the compactness of the rock, and its pigment in a palette. A level from "
          "before OchreV1 starts with every parameter at its default.",
          RockStyle::Ochre);

    if (rockStyle(look) == RockStyle::Ochre) {
        const auto& terrain = session.terrain();
        const bool active = terrain && terrain->scene.visual.version == prkos::terrain::ochreVisualVersion;
        if (!active && !terrainDraft) {
            ImGui::TextWrapped(
                "The rock is still built the old way: OchreV1 needs the Voronoi rib style (2) and "
                "holes that are gaps between ribs (1), under SHAPE.");
        }

        const float resetWidth = ImGui::CalcTextSize("Reset").x + 2 * ImGui::GetStyle().FramePadding.x,
                    gap = ImGui::GetStyle().ItemSpacing.x;
        for (const auto& control : prkos::terrainLookControls) {
            const double value = look.params.*control.field, usual = lookDefault(control);
            const std::string id = "look " + std::string(control.name);
            if (const auto moved = parameterSlider(control, value, id, "", resetWidth + gap)) {
                edit("rock look", [&](auto& edited) { setLookParameter(edited, control, *moved); });
            }
            tip(control.built ? "Changes the openings: the rock is generated again."
                              : "Only paints the rock: nothing is generated again.");
            ImGui::SameLine();
            if (button(("Reset##" + id).c_str(), "Back to the default.", value != usual,
                       "It has its default.")) {
                edit("rock look", [&](auto& edited) { setLookParameter(edited, control, usual); });
            }
        }

        const auto& palette = prkos::terrain::PALETTES[look.params.paletteId];
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * .49f);
        const bool choosing = ImGui::BeginCombo("Palette", capitalised(palette.name).c_str());
        if (!choosing) {
            traceItem("Palette");
            tip("The colours of the rock. Colours of your own, below, stay when it changes.");
        } else {
            for (const auto& preset : prkos::terrain::PALETTES) {
                if (option(capitalised(preset.name).c_str(), "Only paints the rock.", &preset == &palette) &&
                    &preset != &palette) {
                    edit("rock palette", [&](auto& edited) { setLookPalette(edited, preset.name); });
                }
            }
            ImGui::EndCombo();
        }
        for (size_t i = 0; i < prkos::terrain::paletteRoleCount; ++i) {
            const auto role = PaletteRole(i);
            const auto colour = look.colour(role);
            const std::string id = "look " + std::string(prkos::terrain::roleName(role));
            float rgb[] = {colour.r / 255.f, colour.g / 255.f, colour.b / 255.f};
            if (ImGui::ColorEdit3(("##" + id).c_str(), rgb, ImGuiColorEditFlags_NoInputs)) {
                const auto byte = [](float v) {
                    return std::uint8_t(std::lround(std::clamp(v, 0.f, 1.f) * 255));
                };
                edit("rock colour", [&](auto& edited) {
                    setLookColour(edited, role, {byte(rgb[0]), byte(rgb[1]), byte(rgb[2])});
                });
            }
            traceItem(id.c_str());
            tip(roleTexts[i].hint);
            ImGui::SameLine();
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(roleTexts[i].label);
            ImGui::SameLine(ImGui::GetContentRegionMax().x - resetWidth);
            if (button(("Reset##" + id).c_str(), "The palette's colour again.", look.colours[i].has_value(),
                       "It has the palette's colour.")) {
                edit("rock colour", [&](auto& edited) { resetLookColour(edited, role); });
            }
        }

        // What the canvas shows is the editor's business: it is not saved and not undone.
        const auto see = [&](std::optional<MaskView> mask) {
            rockMask = mask;
            paintedRevision.reset(); // the finished picture is of something else
            dirtyCanvas = true;
        };
        ImGui::BeginDisabled(!terrainLayer);
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * .49f);
        const bool viewing = ImGui::BeginCombo("View", rockMask ? maskTexts[size_t(*rockMask)].label : "Off");
        if (!viewing) {
            traceItem("Rock view");
            tip("Paint one of the masks the look is made of on the canvas instead of the rock. Not saved.");
        } else {
            if (option("Off", "The rock as it looks.", !rockMask)) {
                see(std::nullopt);
            }
            for (size_t i = 0; i < std::size(maskTexts); ++i) {
                if (option(maskTexts[i].label, maskTexts[i].legend, rockMask == MaskView(i))) {
                    see(MaskView(i));
                }
            }
            ImGui::EndCombo();
        }
        ImGui::EndDisabled();
        if (rockMask) {
            ImGui::TextWrapped("%s", maskTexts[size_t(*rockMask)].legend);
        }
    }

    if (lookEdit && !ImGui::IsAnyItemActive()) {
        commitTerrain(std::exchange(lookEdit, nullptr));
    }
}

void LevelEditor::maskRock() {
    const auto& terrain = session.terrain();
    const bool masks = terrain && !originalRock &&
                       (terrain->scene.visual.version == prkos::terrain::ochreVisualVersion ||
                        (rockMask && *rockMask >= MaskView::Regions && terrain->scene.finish.active()));
    const auto mask = masks ? rockMask : std::nullopt;
    terrainLayer->setMask(mask);
}
} // namespace foundry
