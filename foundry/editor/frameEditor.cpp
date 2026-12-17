/// @file
/// @brief The visual layers of rooms and tunnels in the inspector: a tunnel's geometry, the structural
/// frame and the wall infill. Their sliders change the level while they move, as one undo step.
#include "levelEditor.hpp"
#include "ui/workspaceControls.hpp"
#include <algorithm>
#include <cmath>
#include <imgui.h>

namespace foundry {
namespace {
using prkos::architecture::FrameDesign;
using prkos::architecture::InfillDesign;
using prkos::architecture::TunnelDesign;
struct Choice {
    const char* key;
    const char* label;
    const char* hint;
};
constexpr Choice supports[] = {
    {"auto", "Automatic", "Arched ribs in a tunnel, posts in a room at least 7 m wide."},
    {"none", "None", "No frame: the rear wall alone."},
    {"post", "Posts", "Columns flaring into the floor and the ceiling."},
    {"arched", "Arched ribs", "Ribs springing into arches towards their neighbours."},
    {"braced", "Braced posts", "Posts with a curved brace up to the ceiling."},
};
constexpr Choice floors[] = {
    {"curved", "Curved", "Round each change of slope into a curve."},
    {"straight", "Straight", "Keep straight runs, with only a short easing at each corner."},
    {"segmented", "Segmented", "Chamfer each change of slope into two straight runs."},
};
constexpr Choice ceilings[] = {
    {"follow", "Follow floor", "Keep the ceiling at the clearance over the floor."},
    {"level", "Level", "A level ceiling over the highest floor, raised by the ceiling rise."},
    {"arched", "Arched", "Arches about nine metres long, rising by the ceiling rise."},
    {"segmented", "Segmented", "Straight segments about three metres long, each clear of the floor."},
};
// A combo over named choices. @return Whether the choice changed.
template <size_t N>
bool combo(const char* label, std::string& key, const Choice (&choices)[N], const char* hint) {
    const auto chosen = std::ranges::find(choices, key, &Choice::key);
    bool changed = false;
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 9.f);
    if (ImGui::BeginCombo(label, chosen == std::end(choices) ? key.c_str() : chosen->label)) {
        for (const auto& choice : choices) {
            if (option(choice.label, choice.hint, key == choice.key) && key != choice.key) {
                key = choice.key;
                changed = true;
            }
        }
        ImGui::EndCombo();
    } else {
        traceItem(label);
        tip(hint);
    }
    return changed;
}
// A slider in metres or a share, rounded to centimetres. Below `automatic` it reads "Automatic" and
// stores -1. @return Whether the value changed.
bool slider(const char* label, double& value, float low, float high, const char* hint,
            float automatic = -INFINITY) {
    auto amount = static_cast<float>(value < 0. && automatic > -INFINITY ? low : value);
    const char* format = amount < automatic ? "Automatic" : "%.2f";
    const bool moved = ImGui::SliderFloat(label, &amount, low, high, format, ImGuiSliderFlags_AlwaysClamp);
    traceItem(label);
    tip(hint);
    if (!moved) {
        return false;
    }
    const double next = amount < automatic ? -1. : std::round(double(amount) * 100.) / 100.;
    const bool changed = next != value;
    value = next;
    return changed;
}
} // namespace

bool LevelEditor::inspectLayers(FrameDesign& frame, InfillDesign& infill, bool tunnel) {
    bool changed = false;
    section("STRUCTURAL FRAME");
    changed |= combo("Support style", frame.support, supports,
                     "How the ribs standing in front of the rear wall carry the ceiling.");
    ImGui::BeginDisabled(frame.support == "none");
    changed |= slider("Frame thickness (m)", frame.thicknessM, 0.f, 1.2f,
                      "The width of a rib's column. At the left end the height it spans chooses it.", .08f);
    changed |= slider("Rib spacing (m)", frame.spacingM, 0.f, 24.f,
                      tunnel ? "The mean distance between ribs; automatic is 2.4 m in a tunnel."
                             : "The mean distance between ribs; automatic is 4.8 m in a room.",
                      1.f);
    changed |= slider("Rib curvature", frame.curvature, 0.f, 1.f,
                      "From straight ribs with small flares to bowed ribs with long, sweeping flares.");
    ImGui::EndDisabled();
    changed |= slider("Terrain embedding (m)", frame.embeddingM, 0.f, 1.5f,
                      "How far the ribs run into the ceiling, and how far rock laps over the shell.");
    section("WALL INFILL");
    changed |= slider("Wall coverage", infill.coverage, 0.f, 1.f,
                      "The share of the rear wall clad in panels. Below one, recessed bays at the panel "
                      "joints show the frame.");
    changed |= slider("Panel spacing (m)", infill.panelSpacingM, 1.f, 12.f,
                      "The pitch of the panel joints along the rear wall.");
    changed |= slider("Window density", infill.windowDensity, -.1f, .8f,
                      "The share of the wall's width given to windows; zero closes them. At the left end "
                      "the room's purpose chooses it.",
                      0.f);
    changed |= slider("Opening distribution", infill.openingSpread, 0.f, 1.f,
                      "From one window in the middle to up to three spread along the wall.");
    return changed;
}

const prkos::architecture::Region* LevelEditor::findTunnel(const prkos::organic::Id& tunnel) const {
    for (const auto& [key, site] : session.islands().architectureSites()) {
        for (const auto& region : site.input.regions) {
            if (region.id == tunnel && region.envelope && region.envelope->tunnel) {
                return &region;
            }
        }
    }
    return nullptr;
}

void LevelEditor::inspectTunnel(const prkos::organic::Id& id) {
    const auto* tunnel = findTunnel(id);
    section("TUNNEL");
    value("ID", prkos::idText(id));
    if (!tunnel) {
        ImGui::TextWrapped("This tunnel is not dug at present. Its settings are kept for when it is.");
        return;
    }
    const auto b = tunnel->bounds;
    ImGui::Text("Length   %.2f m", b.right - b.left);
    const auto& doc = session.document();
    const auto saved = doc.tunnels.find(id);
    const auto current = saved == doc.tunnels.end() ? prkos::TunnelEdit{} : saved->second;
    auto next = current;
    if (*tunnel->envelope->tunnel != current.geometry) {
        ImGui::TextWrapped("Dug plain: this geometry would run the tunnel into a room or up through the "
                           "ground.");
    }
    section("TUNNEL GEOMETRY");
    auto& g = next.geometry;
    combo("Floor profile", g.floorProfile, floors,
          "How the floor eases where its slope changes. It never steps.");
    combo("Ceiling profile", g.ceilingProfile, ceilings,
          "How the ceiling runs over the floor, independently of it.");
    slider("Minimum clearance (m)", g.clearanceM, 2.13f, 8.f,
           "The least clear height over the walking line, anywhere along the tunnel.");
    slider("Ceiling rise (m)", g.ceilingRiseM, 0.f, 4.f,
           "The crown of an arched ceiling, or the extra height of a level one.");
    slider("Entrance flare (m)", g.entranceFlareM, 0.f, 3.f,
           "How much higher the ceiling stands at the left mouth.");
    slider("Exit flare (m)", g.exitFlareM, 0.f, 3.f,
           "How much higher the ceiling stands at the right mouth.");
    slider("Transition length (m)", g.transitionM, .5f, 12.f,
           "Over how long each flare eases into the clearance.");
    ImGui::Checkbox("Auto junction", &g.autoJunction);
    traceItem("Auto junction");
    tip("Meet each room with one shared portal rib and keep the tunnel's own ribs clear of its wall.");
    inspectLayers(next.frame, next.infill, true);
    if (button("Restore automatic tunnel", "Clear this tunnel's settings.", current != prkos::TunnelEdit{},
               "The tunnel is already automatic.")) {
        next = {};
    }
    if (next != current) {
        try {
            editStart = SDL_GetTicksNS();
            session.setTunnel(id, next, amending);
            editName = "tunnel";
            message = "Tunnel updated.";
            dirtyCanvas = true;
        } catch (const std::exception& error) {
            message = error.what();
        }
        amending = ImGui::IsAnyItemActive();
    }
}
} // namespace foundry
