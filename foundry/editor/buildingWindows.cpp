/// @file
/// @brief The windows of buildings (prkos/procgen/buildings/windows.hpp) in the editor: their rectangles
/// drawn on the rear wall of a room or a tunnel in the Building tool's Opening mode, chosen, moved, resized
/// and removed there and with the Select tool, and the inspector's window section.
#include "editing/boxEditing.hpp"
#include "editor/levelEditor.hpp"
#include "prkos/procgen/buildings/windows.hpp"
#include "toolkit/numericInput.hpp"
#include "ui/workspaceControls.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <imgui.h>

namespace foundry {
namespace {
using prkos::Bounds;
using prkos::WorldPoint;
using prkos::buildings::CastWindow;
using prkos::buildings::Window;
using prkos::buildings::WindowKind;

constexpr SDL_Color windowColour{140, 190, 214, 255}, chosenColour{255, 213, 128, 255},
    emptyColour{235, 96, 96, 255}, snapColour{100, 210, 247, 255};
/// A rectangle drawn smaller than this each way is a click.
constexpr double leastSideM = .3;

struct KindText {
    WindowKind kind;
    const char *label, *hint;
};
constexpr KindText kinds[] = {
    {WindowKind::Mosaic, "Mosaic", "Many small panes that fit together, each with a frame of its own."},
    {WindowKind::Honeycomb, "Panorama: honeycomb",
     "One large opening divided by ribs into a few round cells."},
    {WindowKind::BranchNetwork, "Panorama: branches",
     "One large opening with a rib that branches across it."},
    {WindowKind::LongSpan, "Panorama: long span",
     "One large opening, thin forks of ribs near its ends only."},
    {WindowKind::Clerestory, "Clerestory", "A shallow band of openings along the top of the free wall."},
    {WindowKind::Vent, "Vent", "A few small blind recesses, for tunnels and rooms inside the rock."},
    {WindowKind::Plain, "Plain", "One opening with one frame."}};
constexpr const char* roofHint = "In the roof of the room over the rectangle's width, glazed, instead of in "
                                 "its rear wall. Characters walk "
                                 "on it.";
const KindText& textOf(WindowKind kind) {
    return *std::ranges::find(kinds, kind, &KindText::kind);
}
double area(const Bounds& b) {
    return (b.right - b.left) * (b.bottom - b.top);
}
bool inside(const Bounds& b, WorldPoint p) {
    return p.x >= b.left && p.x <= b.right && p.y >= b.top && p.y <= b.bottom;
}
// The rectangle a new window gets from the inspector: all of the wall for a kind that fits itself into it,
// else a part of its upper middle.
Bounds proposedBounds(const Bounds& wall, WindowKind kind) {
    if (kind != WindowKind::Plain && kind != WindowKind::Vent) {
        return wall;
    }
    const double width = wall.right - wall.left, height = wall.bottom - wall.top;
    const double half = std::min(2., width * .3), middle = (wall.left + wall.right) / 2;
    return {middle - half, middle + half, wall.top + height * .15,
            wall.top + height * .15 + std::min(2.5, height * .5)};
}
// What came of a window, for the designer: how many openings, or why there is none.
std::string outcome(const CastWindow* cast, bool roof) {
    const std::string where = roof ? "roof" : "wall";
    if (!cast || cast->area.empty()) {
        return roof ? "Nothing cast: no part of the roof there is free, with nothing on it and the sky over "
                      "it."
                    : "Nothing cast: no part of the wall is free there.";
    }
    if (cast->frames.empty()) {
        return "Nothing cast: what is free of the " + where + " is too small.";
    }
    size_t panes = 0;
    for (const auto& frame : cast->frames) {
        panes += frame.panes.size();
    }
    auto text = std::to_string(panes) + (panes == 1 ? " opening" : " openings");
    return text + (cast->limited ? ", fitted to what is free of the " + where + "." : ".");
}
} // namespace

const std::vector<Window>* LevelEditor::windowsOf(const prkos::Id& owner) const {
    const auto& doc = session.document();
    const auto room = std::ranges::find(doc.buildingRooms, owner, &prkos::buildings::Room::id);
    if (room != doc.buildingRooms.end()) {
        return &room->windows;
    }
    const auto tunnel = std::ranges::find(doc.buildingTunnels, owner, &prkos::buildings::Tunnel::id);
    return tunnel == doc.buildingTunnels.end() ? nullptr : &tunnel->windows;
}

const Window* LevelEditor::selectedWindow() const {
    const auto* windows = chosenWindow ? windowsOf(chosenWindow->owner) : nullptr;
    return windows && chosenWindow->index < windows->size() ? &(*windows)[chosenWindow->index] : nullptr;
}

const CastWindow* LevelEditor::castOf(const WindowPlace& place) const {
    for (const auto& building : castingDraft() ? draftCast : session.buildings()) {
        for (const auto& window : building.windows) {
            if (window.owner == place.owner && window.index == place.index) {
                return &window;
            }
        }
    }
    return nullptr;
}

double LevelEditor::wallLiftM(const prkos::Id& owner) const {
    const auto& doc = session.document();
    const auto tunnel = std::ranges::find(doc.buildingTunnels, owner, &prkos::buildings::Tunnel::id);
    const double depth =
        tunnel == doc.buildingTunnels.end() ? doc.buildingStyle.depthM : tunnel->depth(doc.buildingStyle);
    return visibleView().rise * depth - prkos::walkFrontM;
}

bool LevelEditor::pickBuildingWindow(WorldPoint point, double tolerance, bool within) {
    chosenWindow.reset();
    if (!overlays && tool != Tool::Building) {
        return false; // not shown
    }
    const auto& doc = session.document();
    double smallest = 0;
    auto look = [&](const prkos::Id& owner, const std::vector<Window>& windows) {
        const WorldPoint at{point.x, point.y + (windows.empty() ? 0 : wallLiftM(owner))};
        for (size_t k = 0; k < windows.size(); ++k) {
            const auto& b = windows[k].bounds;
            const unsigned edges = edgesNear(b, at, tolerance);
            if ((edges || (within && inside(b, at))) && (!chosenWindow || area(b) < smallest)) {
                chosenWindow = WindowPlace{owner, k};
                windowEdges = edges;
                smallest = area(b);
            }
        }
    };
    for (const auto& room : doc.buildingRooms) {
        look(room.id, room.windows);
    }
    for (const auto& tunnel : doc.buildingTunnels) {
        look(tunnel.id, tunnel.windows);
    }
    if (!chosenWindow) {
        return false;
    }
    grabWindow(point);
    message = "Window chosen. Drag it to move it, its edges to resize it; Delete removes it.";
    return true;
}

bool LevelEditor::startBuildingWindow(WorldPoint point) {
    const auto& doc = session.document();
    chosenWindow.reset();
    double smallest = 0;
    for (const auto& room : doc.buildingRooms) {
        if (inside(room.bounds, {point.x, point.y + wallLiftM(room.id)}) &&
            (!chosenWindow || area(room.bounds) < smallest)) {
            chosenWindow = WindowPlace{room.id, room.windows.size()};
            smallest = area(room.bounds);
        }
    }
    for (const auto& tunnel : doc.buildingTunnels) {
        if (!chosenWindow && tunnelPartAt(tunnel, {point.x, point.y + wallLiftM(tunnel.id)}, 0, false)) {
            chosenWindow = WindowPlace{tunnel.id, tunnel.windows.size()};
        }
    }
    if (!chosenWindow) {
        return false;
    }
    windowEdges = 0;
    grabWindow(point);
    message = "Drag across the rear wall to draw a window.";
    return true;
}

void LevelEditor::grabWindow(WorldPoint point) {
    const auto& rooms = session.document().buildingRooms;
    selected = chosenWindow->owner;
    kind = std::ranges::find(rooms, selected, &prkos::buildings::Room::id) == rooms.end()
               ? Kind::BuildingTunnel
               : Kind::BuildingRoom;
    resizeEdges = 0;
    tunnelPoint.reset();
    windowGrab = revealWindow = true;
    origin = pointer = point;
    dragging = true;
    inspector = true;
    (tool == Tool::Building ? focusBuildings : focusSelection) = true;
    dirtyCanvas = true;
}

void LevelEditor::followWindowGesture(WorldPoint point, double reach, bool bypass) {
    const auto* windows = chosenWindow ? windowsOf(chosenWindow->owner) : nullptr;
    // A press only changes the window once the pointer moves: a click chooses.
    if (!windows || !ImGui::IsMouseDragging(ImGuiMouseButton_Left, 1.f)) {
        return;
    }
    const auto& doc = session.document();
    const double lift = wallLiftM(chosenWindow->owner);
    const WorldPoint from{origin.x, origin.y + lift};
    WorldPoint to{point.x, point.y + lift};
    const bool snapping = roomSnap && !bypass;
    // It snaps to its room, the windows beside it and the grid.
    std::vector<Bounds> peers;
    const auto room = std::ranges::find(doc.buildingRooms, chosenWindow->owner, &prkos::buildings::Room::id);
    if (room != doc.buildingRooms.end()) {
        peers.push_back(room->bounds);
    }
    for (size_t k = 0; k < windows->size(); ++k) {
        if (k != chosenWindow->index) {
            peers.push_back((*windows)[k].bounds);
        }
    }
    snapX.reset();
    snapY.reset();
    // How far a box with `edges` in the hand goes to land on the nearest line or the grid.
    const auto snap = [&](const Bounds& b, unsigned edges) {
        WorldPoint by{};
        if (!snapping) {
            return by;
        }
        std::vector<SnapLine> lines;
        peerLines(b, peers, true, reach, lines);
        const auto x = snapAxis(b.left, b.right, !edges || (edges & leftEdge), !edges || (edges & rightEdge),
                                lines, canvasGrid().x, reach);
        lines.clear();
        peerLines(b, peers, false, reach, lines);
        const auto y = snapAxis(b.top, b.bottom, !edges || (edges & topEdge), !edges || (edges & bottomEdge),
                                lines, canvasGrid().y, reach);
        snapX = x.line;
        snapY = y.line;
        return WorldPoint{x.correction, y.correction};
    };
    Window next;
    if (const auto* window = selectedWindow()) {
        next = *window;
        const WorldPoint delta{to.x - from.x, to.y - from.y};
        // Pressed on one edge it resizes across that edge alone.
        const auto by = snap(dragBox(window->bounds, windowEdges, delta), windowEdges);
        const bool acrossX = !windowEdges || (windowEdges & (leftEdge | rightEdge)),
                   acrossY = !windowEdges || (windowEdges & (topEdge | bottomEdge));
        next.bounds = dragBox(window->bounds, windowEdges,
                              {delta.x + (acrossX ? by.x : 0), delta.y + (acrossY ? by.y : 0)});
    } else {
        const auto start = snap({from.x, from.x, from.y, from.y}, 0);
        const WorldPoint corner{from.x + start.x, from.y + start.y};
        const auto by = snap({to.x, to.x, to.y, to.y}, 0);
        to = {to.x + by.x, to.y + by.y};
        next = prkos::buildings::windowOf(windowKind,
                                          {std::min(corner.x, to.x), std::max(corner.x, to.x),
                                           std::min(corner.y, to.y), std::max(corner.y, to.y)},
                                          newInRoof(chosenWindow->owner));
        next.seed = freshWindowSeed();
    }
    if (windowDraft == next) {
        return;
    }
    windowDraft = next;
    dirtyCanvas = true;
    if (!next.valid()) {
        draftCast = session.buildings();
        return;
    }
    auto rooms = doc.buildingRooms;
    auto tunnels = doc.buildingTunnels;
    const auto put = [&](auto& owners) {
        for (auto& owner : owners) {
            if (owner.id == chosenWindow->owner) {
                owner.windows.resize(std::max(owner.windows.size(), chosenWindow->index + 1));
                owner.windows[chosenWindow->index] = next;
            }
        }
    };
    put(rooms);
    put(tunnels);
    draftCast = session.draftBuildings(rooms, doc.buildingOpenings, tunnels, doc.buildingPlatforms);
}

void LevelEditor::finishWindowGesture() {
    const auto next = windowDraft;
    windowDraft.reset();
    windowGrab = false;
    draftCast.clear();
    snapX.reset();
    snapY.reset();
    dirtyCanvas = true;
    const auto* windows = chosenWindow ? windowsOf(chosenWindow->owner) : nullptr;
    const auto* window = selectedWindow();
    if (!windows) {
        chosenWindow.reset();
        return;
    }
    const bool drawn = !window;
    if (!next || (window && *next == *window) ||
        (drawn && (next->bounds.right - next->bounds.left < leastSideM ||
                   next->bounds.bottom - next->bounds.top < leastSideM))) {
        if (drawn) {
            chosenWindow.reset();
            message = "Drag across the rear wall to draw a window, or click a wall to open it.";
        }
        return; // a click chooses
    }
    if (!next->valid()) {
        message = "A window needs a width and a height.";
        return;
    }
    auto changed = *windows;
    if (drawn) {
        changed.push_back(*next);
    } else {
        changed[chosenWindow->index] = *next;
    }
    session.setBuildingWindows(chosenWindow->owner, std::move(changed));
    editName = "building window";
    message = std::string(drawn         ? "Window drawn: "
                          : windowEdges ? "Window resized: "
                                        : "Window moved: ") +
              outcome(castOf(*chosenWindow), next->roof);
}

void LevelEditor::deleteBuildingWindow() {
    if (!selectedWindow()) {
        chosenWindow.reset();
        message = "Choose a window to remove.";
        return;
    }
    const auto place = *chosenWindow;
    auto windows = *windowsOf(place.owner);
    windows.erase(windows.begin() + std::ptrdiff_t(place.index));
    chosenWindow.reset();
    session.setBuildingWindows(place.owner, std::move(windows));
    editName = "building window";
    message = "Window removed: the wall is whole there.";
    dirtyCanvas = true;
}

std::uint32_t LevelEditor::freshWindowSeed() const {
    std::uint32_t last = 0;
    const auto& doc = session.document();
    const auto look = [&](const auto& owners) {
        for (const auto& owner : owners) {
            for (const auto& window : owner.windows) {
                last = std::max(last, window.seed);
            }
        }
    };
    look(doc.buildingRooms);
    look(doc.buildingTunnels);
    return last + 1;
}

bool LevelEditor::newInRoof(const prkos::Id& owner) const {
    const auto& rooms = session.document().buildingRooms;
    return windowInRoof && windowKind != WindowKind::Vent &&
           std::ranges::find(rooms, owner, &prkos::buildings::Room::id) != rooms.end();
}

void LevelEditor::chooseWindowKind() {
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 11.f);
    if (ImGui::BeginCombo("##new window", textOf(windowKind).label)) {
        for (const auto& choice : kinds) {
            if (option(choice.label, choice.hint, choice.kind == windowKind)) {
                windowKind = choice.kind;
            }
        }
        ImGui::EndCombo();
    } else {
        traceItem("New window");
        tip("The kind of the next window: drag a rectangle across the rear wall of a room or a tunnel.");
    }
    ImGui::SameLine();
    ImGui::Checkbox("Roof##new window", &windowInRoof);
    traceItem("New window in the roof");
    tip(roofHint);
}

void LevelEditor::drawWindowGuides(SDL_Renderer* renderer, const prkos::Camera& camera,
                                   const prkos::Viewport& view, float scale) {
    const double tick = 5 * scale / camera.pixelsPerMeter(view);
    auto line = [&](WorldPoint a, WorldPoint b) {
        const auto p = camera.project(a, view), q = camera.project(b, view);
        checkSdl(SDL_RenderLine(renderer, float(p.x), float(p.y), float(q.x), float(q.y)), "Draw a window");
    };
    // On the wall, as it is seen: higher by what the view raises its depth.
    auto box = [&](const prkos::Id& owner, Bounds b, bool corners) {
        const double lift = wallLiftM(owner);
        b.top -= lift;
        b.bottom -= lift;
        line({b.left, b.top}, {b.right, b.top});
        line({b.right, b.top}, {b.right, b.bottom});
        line({b.right, b.bottom}, {b.left, b.bottom});
        line({b.left, b.bottom}, {b.left, b.top});
        for (const double x : {b.left, b.right}) {
            for (const double y : {b.top, b.bottom}) {
                if (corners) {
                    line({x - tick, y}, {x + tick, y});
                    line({x, y - tick}, {x, y + tick});
                }
            }
        }
    };
    const bool shown = overlays || tool == Tool::Building;
    const auto guides = [&](const prkos::Id& owner, const std::vector<Window>& windows) {
        for (size_t k = 0; k < windows.size(); ++k) {
            const WindowPlace place{owner, k};
            const bool current = chosenWindow == place;
            if ((current && windowDraft) || !(shown || current)) {
                continue; // drawn where it would go, below
            }
            const auto* cast = castOf(place);
            color(renderer, current                         ? chosenColour
                            : !cast || cast->frames.empty() ? emptyColour
                                                            : windowColour);
            box(owner, windows[k].bounds, current);
        }
    };
    for (const auto& room : session.document().buildingRooms) {
        guides(room.id, room.windows);
    }
    for (const auto& tunnel : session.document().buildingTunnels) {
        guides(tunnel.id, tunnel.windows);
    }
    if (!windowDraft || !chosenWindow) {
        return;
    }
    const auto& b = windowDraft->bounds;
    const double lift = wallLiftM(chosenWindow->owner);
    color(renderer, chosenColour);
    box(chosenWindow->owner, b, true);
    color(renderer, snapColour);
    if (snapX) {
        line({*snapX, b.top - lift - .3}, {*snapX, b.bottom - lift + .3});
    }
    if (snapY) {
        line({b.left - .3, *snapY - lift}, {b.right + .3, *snapY - lift});
    }
    char size[64];
    std::snprintf(size, sizeof size, "%.2f x %.2f m", b.right - b.left, b.bottom - b.top);
    auto at = camera.project({b.right, b.bottom - lift}, view);
    at.x += 8 * scale;
    canvasNotes.push_back({at, size, chosenColour});
}

void LevelEditor::inspectWindows(const prkos::Id& ownerId, const Bounds& wall) {
    const auto owner = ownerId; // an edit replaces the room or tunnel it came from
    auto windows = *windowsOf(owner);
    const auto before = windows;
    section("WINDOWS");
    for (size_t k = 0; k < windows.size(); ++k) {
        const auto& b = windows[k].bounds;
        char label[128];
        std::snprintf(
            label, sizeof label, "Window %zu   %s   %.1f x %.1f m###window%zu", k + 1,
            (std::string(textOf(windows[k].kind).label) + (windows[k].roof ? ", roof" : "")).c_str(),
            b.right - b.left, b.bottom - b.top, k);
        if (option(label, "Choose this window.", chosenWindow == WindowPlace{owner, k})) {
            cancelGesture();
            chosenWindow = WindowPlace{owner, k};
            dirtyCanvas = true;
        }
        traceItem(("Window " + std::to_string(k + 1)).c_str());
        if (revealWindow && chosenWindow == WindowPlace{owner, k}) {
            ImGui::SetScrollHereY(0);
            revealWindow = false;
        }
    }
    bool removed = false;
    if (chosenWindow && chosenWindow->owner == owner && chosenWindow->index < windows.size()) {
        auto& w = windows[chosenWindow->index];
        ImGui::TextWrapped("%s", outcome(castOf(*chosenWindow), w.roof).c_str());
        if (ImGui::BeginCombo("Type##window", textOf(w.kind).label)) {
            for (const auto& choice : kinds) {
                if (option(choice.label, choice.hint, choice.kind == w.kind) && choice.kind != w.kind) {
                    // With the sizes that suit it, where it is and with its arrangement.
                    const auto seed = w.seed;
                    const bool glazed = w.glazed;
                    w = prkos::buildings::windowOf(choice.kind, w.bounds,
                                                   w.roof && choice.kind != WindowKind::Vent);
                    w.glazed = glazed;
                    w.seed = seed;
                }
            }
            ImGui::EndCombo();
        } else {
            traceItem("Type##window");
            tip("What the rectangle is filled with. Another type starts with the sizes that suit it.");
        }
        const auto& rooms = session.document().buildingRooms;
        if (w.kind != WindowKind::Vent &&
            std::ranges::find(rooms, owner, &prkos::buildings::Room::id) != rooms.end()) {
            bool roof = w.roof;
            if (ImGui::Checkbox("In the roof##window", &roof)) {
                const auto seed = w.seed;
                w = prkos::buildings::windowOf(w.kind, w.bounds, roof);
                w.seed = seed;
            }
            traceItem("In the roof##window");
            tip(roofHint);
        }
        if (w.kind != WindowKind::Vent && !w.roof) {
            ImGui::Checkbox("Glass##window", &w.glazed);
            traceItem("Glass##window");
            tip("Glass in its openings. A window in a roof always has it.");
        }
        const auto slider = [&](const char* label, double& field, float low, float high, const char* hint) {
            float shown = float(field);
            if (ImGui::SliderFloat(label, &shown, low, high, "%.2f", ImGuiSliderFlags_AlwaysClamp)) {
                field = shown;
            }
            traceItem(label);
            tip(hint);
        };
        const bool panorama = prkos::buildings::isPanorama(w.kind), plain = w.kind == WindowKind::Plain;
        const bool cells = !plain && w.kind != WindowKind::BranchNetwork && w.kind != WindowKind::LongSpan;
        if (cells) {
            const int most = w.kind == WindowKind::Vent ? 5 : w.kind == WindowKind::Honeycomb ? 12 : 60;
            ImGui::SliderInt("Cell count##window", &w.cells, 0, most, w.cells ? "%d" : "Auto",
                             ImGuiSliderFlags_AlwaysClamp);
            traceItem("Cell count##window");
            tip("How many panes to aim for; Auto goes by the area. Cells too small for a pane are left out.");
            slider("Size variety##window", w.variety, 0.f, 1.5f,
                   "How unlike in size the cells are: 0 all alike.");
        }
        if (!plain) {
            slider("Organic##window", w.organic, 0.f, 2.f,
                   "How far the borders between the cells, the outline and the ribs bend.");
        }
        if (cells && !panorama) {
            slider("Frame gap (m)##window", w.gapM, .05f, .6f, "The plain wall left between two frames.");
        }
        slider("Frame width (m)##window", w.frameM, .05f, .3f, "How wide the clean ceramic of a frame is.");
        if (panorama) {
            slider("Rib width (m)##window", w.ribM, .08f, .5f,
                   "How wide the main ribs are; branches are thinner.");
        }
        slider("Rounding (m)##window", w.radiusM, 0.f, 5.f,
               "How round the corners of its openings are at most; a small opening takes what it can.");
        toolkit::inputNumber("Seed##window", w.seed);
        traceItem("Seed##window");
        tip("Enter applies it. Every seed is another arrangement, always the same one.");
        ImGui::SameLine();
        if (button("Next##window", "Another arrangement: the next seed.")) {
            ++w.seed;
        }
        const std::pair<const char*, double*> sides[] = {{"Left (m)##window", &w.bounds.left},
                                                         {"Right (m)##window", &w.bounds.right},
                                                         {"Top (m)##window", &w.bounds.top},
                                                         {"Bottom (m)##window", &w.bounds.bottom}};
        for (const auto& [label, field] : sides) {
            toolkit::inputNumber(label, *field);
            traceItem(label);
            tip("Enter applies the value. The rectangle stays as it is; what is cast keeps to the free wall "
                "inside it.");
        }
        removed = button("Remove window", "Close this window: its wall or roof is whole again. Delete");
    }
    if (removed) {
        editStart = SDL_GetTicksNS();
        deleteBuildingWindow();
        return;
    }
    const bool added = button("Add window", "Add a window of the type beside to this rear wall. Or drag a "
                                            "rectangle on the wall in the Building tool's Opening mode.");
    ImGui::SameLine();
    chooseWindowKind();
    if (added) {
        windows.push_back(
            prkos::buildings::windowOf(windowKind, proposedBounds(wall, windowKind), newInRoof(owner)));
        windows.back().seed = freshWindowSeed();
        chosenWindow = WindowPlace{owner, windows.size() - 1};
    }
    if (windows != before) {
        const bool inRoof = !windows.empty() && windows.back().roof;
        try {
            editStart = SDL_GetTicksNS();
            session.setBuildingWindows(owner, std::move(windows), amending);
            editName = "building window";
            message = added ? "Window added: " + outcome(castOf(*chosenWindow), inRoof) : "Window updated.";
            dirtyCanvas = true;
        } catch (const std::exception& error) {
            message = error.what();
        }
        amending = ImGui::IsAnyItemActive();
    } else {
        amending = amending && ImGui::IsAnyItemActive();
    }
}
} // namespace foundry
