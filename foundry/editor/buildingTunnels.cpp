/// @file
/// @brief The Building tool's Tunnel mode: building tunnels (prkos/procgen/buildings) drawn point by point
/// with the rules of editing/tunnelEditing, branched from other tunnels, their points, segments and widths
/// dragged with the cast buildings following live, and the inspector's tunnel sections.
#include "editor/levelEditor.hpp"
#include "toolkit/numericInput.hpp"
#include "ui/workspaceControls.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <imgui.h>
#include <numbers>

namespace foundry {
namespace {
using prkos::WorldPoint;
using prkos::buildings::Tunnel;
using prkos::buildings::TunnelLine;

constexpr SDL_Color lineColour{150, 205, 168, 255}, referenceColour{255, 176, 64, 255},
    handleColour{255, 213, 128, 255}, snapColour{100, 210, 247, 255};

bool apart(WorldPoint a, WorldPoint b) {
    return std::hypot(a.x - b.x, a.y - b.y) >= prkos::minimumPointSpacingM;
}
WorldPoint lerp(WorldPoint a, WorldPoint b, double t) {
    return {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t};
}
// The settings of `from` for a new tunnel: a branch is drawn as the tunnel it leaves.
Tunnel settingsOf(const Tunnel& from) {
    auto settings = from;
    settings.id.clear();
    settings.points.clear();
    return settings;
}
} // namespace

const Tunnel* LevelEditor::selectedTunnel() const {
    if (kind != Kind::BuildingTunnel) {
        return nullptr;
    }
    const auto& tunnels = session.document().buildingTunnels;
    const auto it = std::ranges::find(tunnels, selected, &Tunnel::id);
    return it == tunnels.end() ? nullptr : &*it;
}

void LevelEditor::chooseBuildingMode(BuildingMode mode) {
    cancelGesture();
    chosenOpening.reset();
    chosenWindow.reset();
    buildingMode = mode;
    tool = Tool::Building;
    inspector = true;
    focusBuildings = true;
    dirtyCanvas = true;
    message =
        mode == BuildingMode::Room
            ? "Drag a rectangle to draw a room. Drag a room to move it, its edges to resize it."
        : mode == BuildingMode::Opening
            ? "Click a wall, a partition, a deck or a roof to open it; drag across a rear wall to draw a "
              "window."
        : mode == BuildingMode::Tunnel
            ? "Click to place the points of a tunnel; double-click or Enter finishes it. A click on a "
              "tunnel starts a branch."
        : mode == BuildingMode::Lamp
            ? "Click near a wall, the ceiling or the floor of a room to hang a lamp there."
            : "Click to place the points of a platform's top; double-click or Enter finishes it. Its "
              "supports are placed as it is drawn.";
}

void LevelEditor::previewTunnel(std::optional<Tunnel> next) {
    if (next && !next->valid()) {
        next.reset();
    }
    if (next == tunnelPreview) {
        return;
    }
    tunnelPreview = std::move(next);
    dirtyCanvas = true;
    draftCast = {};
    if (!tunnelPreview) {
        return;
    }
    // Cast as the session will once it is committed: a moved tunnel's entrances follow it.
    const auto& doc = session.document();
    auto tunnels = doc.buildingTunnels;
    auto openings = doc.buildingOpenings;
    const auto it = std::ranges::find(tunnels, tunnelPreview->id, &Tunnel::id);
    if (it == tunnels.end()) {
        tunnels.push_back(*tunnelPreview);
    } else {
        if (it->points != tunnelPreview->points || it->line != tunnelPreview->line) {
            for (auto& opening : openings) {
                if (opening.kind == prkos::buildings::OpeningKind::Entrance && opening.other == it->id) {
                    opening.at.reset();
                }
            }
        }
        carryWindows(*it, *tunnelPreview);
        *it = *tunnelPreview;
    }
    draftCast = session.draftBuildings(doc.buildingRooms, openings, tunnels, doc.buildingPlatforms);
}

void LevelEditor::pressTunnel(WorldPoint raw, WorldPoint snapped, double tolerance) {
    if (tunnelDraft) {
        // The first click of a double click placed the last point.
        if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
            finishTunnelDraft();
            return;
        }
        if (!apart(tunnelDraft->points.back().at, snapped)) {
            message = "That is where the last point is. Double-click or Enter finishes the tunnel.";
            return;
        }
        tunnelDraft->points.push_back({snapped});
        dirtyCanvas = true;
        message = "Point placed. Double-click or Enter finishes; Backspace takes it back; Esc cancels.";
        return;
    }
    // The selected tunnel's points and width handles are dragged; anywhere else a tunnel starts.
    if (const auto* tunnel = selectedTunnel()) {
        const auto part = tunnelPartAt(*tunnel, raw, tolerance, true);
        if (part && part->kind != TunnelPart::Segment) {
            tunnelGrab = part;
            tunnelPoint = part->index;
            origin = pointer = raw;
            dragging = true;
            dirtyCanvas = true;
            message = part->kind == TunnelPart::Point
                          ? "Drag the point to change the path; Delete removes it."
                          : "Drag the handle to change the width at this point.";
            return;
        }
    }
    const auto& doc = session.document();
    Tunnel next;
    const prkos::buildings::Tunnel* trunk = nullptr;
    if (tunnelSnap.target == TunnelTarget::Tunnel || tunnelSnap.target == TunnelTarget::TunnelEnd) {
        const auto it = std::ranges::find(doc.buildingTunnels, tunnelSnap.owner, &Tunnel::id);
        if (it != doc.buildingTunnels.end()) {
            trunk = &*it;
            next = settingsOf(*it);
        }
    }
    next.line = tunnelLine;
    // With the identifier it will get, so that its cast does not change when it is added.
    auto copy = doc;
    next.id = copy.allocateId("tunnel");
    next.points = {{snapped}};
    message = trunk ? "Branch of " + prkos::idText(trunk->id) +
                          " started. Click to place points; double-click or Enter finishes."
                    : "Tunnel started. Click to place points; double-click or Enter finishes; Esc cancels.";
    tunnelDraft = std::move(next);
    selected.clear();
    kind = Kind::None;
    tunnelPoint.reset();
    dirtyCanvas = true;
}

void LevelEditor::followTunnelGesture(WorldPoint& point, double reach, bool bypass) {
    const auto& doc = session.document();
    const bool snapping = roomSnap && !bypass;
    const bool steps = ImGui::GetIO().KeyShift;
    auto snapAt = [&](WorldPoint at, const prkos::Id& skip, std::optional<WorldPoint> from) {
        if (steps && from) {
            return TunnelSnap{
                constrainDirection(*from, at, snapping ? canvasGrid() : SnapGrid{}), TunnelTarget::Step, {}};
        }
        if (!snapping) {
            return TunnelSnap{at, TunnelTarget::Free, {}};
        }
        return snapTunnelPoint(at, reach, canvasGrid(), doc.buildingTunnels, doc.buildingRooms,
                               session.buildings(), skip);
    };
    auto show = [&](const TunnelSnap& snap) {
        if (!(snap.at == tunnelSnap.at) || snap.target != tunnelSnap.target ||
            snap.owner != tunnelSnap.owner) {
            tunnelSnap = snap;
            dirtyCanvas = true;
        }
    };
    if (tunnelGrab) {
        const auto* tunnel = selectedTunnel();
        // A press only changes the tunnel once the pointer moves: a click chooses.
        if (!tunnel || !dragging || !ImGui::IsMouseDragging(ImGuiMouseButton_Left, 1.f)) {
            return;
        }
        auto next = *tunnel;
        const auto k = tunnelGrab->index;
        if (tunnelGrab->kind == TunnelPart::Point) {
            std::optional<WorldPoint> from;
            if (k > 0) {
                from = tunnel->points[k - 1].at;
            } else if (k + 1 < tunnel->points.size()) {
                from = tunnel->points[k + 1].at;
            }
            const auto snap = snapAt(point, tunnel->id, from);
            show(snap);
            point = snap.at;
            next.points[k].at = point;
        } else if (tunnelGrab->kind == TunnelPart::Segment) {
            WorldPoint delta{point.x - origin.x, point.y - origin.y};
            if (snapping) {
                delta = canvasGrid().by(delta);
            }
            for (const auto end : {k, k + 1}) {
                next.points[end].at = {tunnel->points[end].at.x + delta.x,
                                       tunnel->points[end].at.y + delta.y};
            }
        } else {
            next.points[k].widthM = widthFromHandle(*tunnel, k, point, snapping ? .1 : 0);
        }
        // A point dragged onto its neighbour would leave no segment: the tunnel waits where it was.
        if (next.valid()) {
            previewTunnel(std::move(next));
        }
        return;
    }
    // Drawing: the pointer snaps before the click, so that the target shows.
    std::optional<WorldPoint> from;
    if (tunnelDraft) {
        from = tunnelDraft->points.back().at;
    }
    const auto snap = snapAt(point, {}, from);
    show(snap);
    point = snap.at;
    if (tunnelDraft) {
        auto next = *tunnelDraft;
        if (apart(next.points.back().at, point)) {
            next.points.push_back({point});
        }
        previewTunnel(next.points.size() >= 2 ? std::optional{std::move(next)} : std::nullopt);
    }
}

void LevelEditor::finishTunnelGesture() {
    const auto grab = tunnelGrab;
    const auto next = tunnelPreview;
    tunnelGrab.reset();
    tunnelSnap = {};
    previewTunnel(std::nullopt);
    const auto* tunnel = selectedTunnel();
    if (!grab || !next || !tunnel || *next == *tunnel) {
        return; // a click chooses
    }
    session.setBuildingTunnel(*next);
    editName = "building tunnel";
    message = grab->kind == TunnelPart::Point     ? "Point moved."
              : grab->kind == TunnelPart::Segment ? "Segment moved."
                                                  : "Width changed: it changes evenly to the points beside.";
}

void LevelEditor::finishTunnelDraft() {
    if (!tunnelDraft) {
        return;
    }
    if (!tunnelDraft->valid()) {
        message = "Place a second point first: a tunnel needs two points apart.";
        return;
    }
    const auto next = *tunnelDraft;
    tunnelDraft.reset();
    tunnelSnap = {};
    previewTunnel(std::nullopt);
    selected = session.addBuildingTunnel(next);
    kind = Kind::BuildingTunnel;
    tunnelPoint.reset();
    focusBuildings = true;
    inspector = true;
    editName = "building tunnel";
    message = "Tunnel drawn. Drag its points or width handles to change it; Delete removes it.";
}

void LevelEditor::retractTunnelPoint() {
    if (!tunnelDraft) {
        return;
    }
    tunnelDraft->points.pop_back();
    dirtyCanvas = true;
    if (tunnelDraft->points.empty()) {
        tunnelDraft.reset();
        previewTunnel(std::nullopt);
        message = "Tunnel cancelled.";
        return;
    }
    auto next = *tunnelDraft;
    if (apart(next.points.back().at, pointer)) {
        next.points.push_back({pointer});
    }
    previewTunnel(next.points.size() >= 2 ? std::optional{std::move(next)} : std::nullopt);
    message = "Point taken back.";
}

bool LevelEditor::pickBuildingTunnel(WorldPoint point, double tolerance, const prkos::Id& previous,
                                     bool space) {
    const auto& tunnels = session.document().buildingTunnels;
    auto onLine = [&](const std::optional<TunnelPart>& part) {
        return part && (part->kind != TunnelPart::Segment ||
                        std::hypot(part->at.x - point.x, part->at.y - point.y) <= tolerance);
    };
    const Tunnel* hit = nullptr;
    std::optional<TunnelPart> part;
    if (!space) {
        const auto it = std::ranges::find(tunnels, previous, &Tunnel::id);
        if (it != tunnels.end()) {
            if (auto found = tunnelPartAt(*it, point, tolerance, true); onLine(found)) {
                hit = &*it;
                part = found;
            }
        }
    }
    // The last drawn lies on top.
    for (auto it = tunnels.rbegin(); !hit && it != tunnels.rend(); ++it) {
        auto found = tunnelPartAt(*it, point, tolerance, false);
        if (space ? found.has_value() : onLine(found)) {
            hit = &*it;
            part = found;
        }
    }
    if (!hit) {
        return false;
    }
    const bool again = hit->id == previous;
    selected = hit->id;
    kind = Kind::BuildingTunnel;
    tunnelPoint = part->kind == TunnelPart::Segment ? std::nullopt : std::optional{part->index};
    (tool == Tool::Building ? focusBuildings : focusSelection) = true;
    dirtyCanvas = true;
    if (again && part->kind == TunnelPart::Segment && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
        // On the line, at a step of the grid along it while snapping.
        const bool snapping = roomSnap && !ImGui::GetIO().KeyAlt;
        const auto a = hit->points[part->index].at, b = hit->points[part->index + 1].at;
        const auto at = pointOnSegment(point, a, b, snapping ? canvasGrid() : SnapGrid{}, tolerance);
        const auto inserted = withPoint(*hit, part->index, at);
        session.setBuildingTunnel(inserted);
        tunnelPoint = part->index + 1;
        editName = "building tunnel";
        message = "Point inserted. Drag it to bend the tunnel.";
        return true;
    }
    tunnelGrab = part;
    origin = pointer = point;
    dragging = true;
    message = part->kind == TunnelPart::Segment
                  ? "Tunnel selected. Drag the segment to move it; double-click it to insert a point."
                  : "Point chosen. Drag it to change the path; Delete removes it.";
    return true;
}

void LevelEditor::deleteBuildingTunnel() {
    const auto* tunnel = selectedTunnel();
    if (!tunnel) {
        return;
    }
    editName = "building tunnel";
    if (tunnelPoint && *tunnelPoint < tunnel->points.size() && tunnel->points.size() > 2) {
        auto next = *tunnel;
        next.points.erase(next.points.begin() + std::ptrdiff_t(*tunnelPoint));
        tunnelPoint.reset();
        session.setBuildingTunnel(next);
        message = "Point removed.";
        return;
    }
    const bool point = tunnelPoint.has_value();
    const auto id = tunnel->id; // the edit replaces the tunnel it refers to
    tunnelPoint.reset();
    session.erase(id);
    selected.clear();
    kind = Kind::None;
    message = point ? "Tunnel removed: a tunnel keeps at least two points." : "Tunnel removed.";
}

void LevelEditor::drawTunnelGuides(SDL_Renderer* renderer, const prkos::Camera& camera,
                                   const prkos::Viewport& view, float scale) {
    const double pixel = scale / camera.pixelsPerMeter(view); // metres in a pixel of the interface
    auto line = [&](WorldPoint a, WorldPoint b) {
        const auto p = camera.project(a, view), q = camera.project(b, view);
        checkSdl(SDL_RenderLine(renderer, float(p.x), float(p.y), float(q.x), float(q.y)), "Draw a tunnel");
    };
    // A line in dashes: `pattern` is drawn and skipped in turn, in pixels.
    auto dashed = [&](WorldPoint a, WorldPoint b, std::initializer_list<double> pattern) {
        const double length = std::hypot(b.x - a.x, b.y - a.y);
        double at = 0;
        for (size_t i = 0; at < length; ++i) {
            const double next = std::min(length, at + pattern.begin()[i % pattern.size()] * pixel);
            if (i % 2 == 0) {
                line(lerp(a, b, at / length), lerp(a, b, next / length));
            }
            at = next;
        }
    };
    auto square = [&](WorldPoint p, double r) {
        r *= pixel;
        line({p.x - r, p.y - r}, {p.x + r, p.y - r});
        line({p.x + r, p.y - r}, {p.x + r, p.y + r});
        line({p.x + r, p.y + r}, {p.x - r, p.y + r});
        line({p.x - r, p.y + r}, {p.x - r, p.y - r});
    };
    auto diamond = [&](WorldPoint p, double r) {
        r *= pixel;
        line({p.x, p.y - r}, {p.x + r, p.y});
        line({p.x + r, p.y}, {p.x, p.y + r});
        line({p.x, p.y + r}, {p.x - r, p.y});
        line({p.x - r, p.y}, {p.x, p.y - r});
    };
    auto circle = [&](WorldPoint p, double r) {
        r *= pixel;
        constexpr int sides = 16;
        for (int k = 0; k < sides; ++k) {
            const double a = 2 * std::numbers::pi * k / sides, b = 2 * std::numbers::pi * (k + 1) / sides;
            line({p.x + r * std::cos(a), p.y + r * std::sin(a)},
                 {p.x + r * std::cos(b), p.y + r * std::sin(b)});
        }
    };
    auto note = [&](WorldPoint at, std::string text, SDL_Color colour) {
        auto pixelAt = camera.project(at, view);
        pixelAt.x += 10 * scale;
        pixelAt.y += 4 * scale;
        canvasNotes.push_back({pixelAt, std::move(text), colour});
    };
    // The reference line: a floor solid, with ticks toward the free space where it is chosen; a centre
    // line dashed; a shaft's axis dash-dotted.
    auto reference = [&](const Tunnel& tunnel, bool chosen) {
        for (size_t s = 0; s + 1 < tunnel.points.size(); ++s) {
            const auto a = tunnel.points[s].at, b = tunnel.points[s + 1].at;
            if (prkos::buildings::isShaft(a, b)) {
                dashed(a, b, {12, 4, 2, 4});
                continue;
            }
            if (tunnel.line == TunnelLine::Centre) {
                dashed(a, b, {10, 6});
                continue;
            }
            line(a, b);
            if (!chosen) {
                continue;
            }
            const auto up = freeSide(a, b);
            const double length = std::hypot(b.x - a.x, b.y - a.y), every = 16 * pixel, tick = 6 * pixel;
            for (double at = every / 2; at < length; at += every) {
                const auto p = lerp(a, b, at / length);
                line(p, {p.x + up.x * tick, p.y + up.y * tick});
            }
        }
    };
    const auto& doc = session.document();
    const auto* chosen = selectedTunnel();
    const bool shown = overlays || tool == Tool::Building;
    for (const auto& tunnel : doc.buildingTunnels) {
        const bool current = chosen && tunnel.id == chosen->id;
        if ((current && tunnelPreview) || !(shown || current)) {
            continue; // the one being edited is drawn where it would go, below
        }
        color(renderer, current ? referenceColour : lineColour);
        reference(tunnel, current);
    }
    // The tunnel being drawn or edited: its line, its points and, once drawn, its width handles.
    const Tunnel* edited = tunnelPreview ? &*tunnelPreview : tunnelDraft ? &*tunnelDraft : chosen;
    if (edited) {
        color(renderer, referenceColour);
        reference(*edited, true);
        const auto& points = edited->points;
        const size_t placed = tunnelDraft ? tunnelDraft->points.size() : points.size();
        color(renderer, handleColour);
        for (size_t k = 0; k < std::min(placed, points.size()); ++k) {
            square(points[k].at, tunnelPoint == k ? 5 : 3.5);
        }
        if (!tunnelDraft && points.size() >= 2) {
            for (size_t k = 0; k < points.size(); ++k) {
                const auto handle = widthHandle(*edited, k);
                dashed(points[k].at, handle, {3, 3});
                diamond(handle, tunnelGrab && tunnelGrab->kind == TunnelPart::Width && tunnelGrab->index == k
                                    ? 6
                                    : 4.5);
            }
        }
    }
    // The target the pointer snaps to, before the click.
    const bool drawing = tool == Tool::Building && buildingMode == BuildingMode::Tunnel;
    const bool movingPoint = tunnelGrab && tunnelGrab->kind == TunnelPart::Point && tunnelPreview;
    if ((drawing || movingPoint) && tunnelSnap.target > TunnelTarget::Grid) {
        color(renderer, snapColour);
        circle(tunnelSnap.at, 7);
        note(tunnelSnap.at, targetName(tunnelSnap.target), snapColour);
    }
    // The active segment: drawn to the pointer, or ending at the point being moved.
    std::optional<std::pair<WorldPoint, WorldPoint>> active;
    if (tunnelDraft && tunnelPreview && tunnelPreview->points.size() > tunnelDraft->points.size()) {
        const auto& p = tunnelPreview->points;
        active = std::pair{p[p.size() - 2].at, p.back().at};
    } else if (movingPoint) {
        const auto& p = tunnelPreview->points;
        const auto k = tunnelGrab->index;
        if (k > 0) {
            active = std::pair{p[k - 1].at, p[k].at};
        } else if (p.size() > 1) {
            active = std::pair{p[1].at, p[0].at};
        }
    }
    if (active) {
        const auto [a, b] = *active;
        char text[96];
        std::snprintf(text, sizeof text, "%.2f m   %.1f deg%s", std::hypot(b.x - a.x, b.y - a.y),
                      slopeDeg(a, b), prkos::buildings::isShaft(a, b) ? "   shaft" : "");
        auto at = b;
        at.y += 18 * pixel;
        note(at, text, referenceColour);
    }
}

void LevelEditor::inspectBuildingTunnel(prkos::Camera& camera) {
    const auto* tunnel = selectedTunnel();
    if (!tunnel) {
        return;
    }
    const auto& doc = session.document();
    section("BUILDING TUNNEL");
    value("ID", prkos::idText(tunnel->id));
    double length = 0;
    for (size_t k = 1; k < tunnel->points.size(); ++k) {
        const auto a = tunnel->points[k - 1].at, b = tunnel->points[k].at;
        length += std::hypot(b.x - a.x, b.y - a.y);
    }
    ImGui::Text("Length   %.2f m     Points   %zu", length, tunnel->points.size());
    auto next = *tunnel;
    if (ImGui::RadioButton("Floor line", next.line == TunnelLine::Floor)) {
        next.line = TunnelLine::Floor;
    }
    traceItem("Floor line");
    tip("The drawn line is the floor, where characters walk; the space lies above it.");
    ImGui::SameLine();
    if (ImGui::RadioButton("Centerline", next.line == TunnelLine::Centre)) {
        next.line = TunnelLine::Centre;
    }
    traceItem("Centerline");
    tip("The drawn line runs through the middle of the space: a wider tunnel widens to both sides. A "
        "shaft's line is always its axis.");
    auto slider = [&](const char* label, double& field, float low, float high, const char* hint) {
        float shown = float(field);
        if (ImGui::SliderFloat(label, &shown, low, high, "%.2f")) {
            field = shown;
        }
        traceItem(label);
        tip(hint);
    };
    slider("Clear width (m)", next.clearWidthM, .5f, 12.f,
           "The free space across the tunnel, square to its line and without the walls: a corridor's clear "
           "height, a shaft's clear width. A point can set its own.");
    ImGui::Checkbox("Inherit building settings", &next.inherit);
    traceItem("Inherit building settings");
    tip("Take the wall thickness and the depth from the buildings' casting style.");
    if (tunnel->inherit && !next.inherit) {
        // From the values it had: the tunnel does not change until a slider moves.
        next.wallM = doc.buildingStyle.wallM;
        next.depthM = doc.buildingStyle.depthM;
    }
    ImGui::BeginDisabled(next.inherit);
    auto wall = next.wall(doc.buildingStyle), depth = next.depth(doc.buildingStyle);
    slider("Wall thickness (m)", wall, .1f, 2.f, "How thick the tunnel's structure is.");
    slider("Depth (m)##tunnel", depth, .5f, 20.f, "How far back from the front the tunnel reaches.");
    ImGui::EndDisabled();
    if (!next.inherit) {
        next.wallM = wall;
        next.depthM = depth;
    }
    slider("Corner radius (m)", next.cornerRadiusM, 0.f, 10.f, "How round the tunnel's bends are inside.");
    slider("Junction radius (m)", next.junctionRadiusM, 0.f, 5.f,
           "How round its junctions with other tunnels and with rooms are.");
    ImGui::Checkbox("Auto connect", &next.autoConnect);
    traceItem("Auto connect");
    tip("Join its space with the tunnels it crosses that allow it too: no walls inside a junction. Off: "
        "each keeps its walls.");
    ImGui::SameLine();
    ImGui::Checkbox("Terrain masking", &next.terrainMasking);
    traceItem("Terrain masking");
    tip("Cut the terrain where the tunnel lies in it, so that the passage shows. Off: the rock covers it.");

    constexpr int unsaid = -1;
    int orbs = next.inhabitants.value_or(unsaid);
    if (toolkit::inputNumber("Orbs per room##tunnel", orbs, std::optional<int>{unsaid})) {
        next.inhabitants = orbs == unsaid ? std::nullopt : std::optional<int>{orbs};
    }
    traceItem("Orbs per room##tunnel");
    tip("How many pollen orbs live in this tunnel, as in a room: so many when the level starts, and never "
        "more. They do not leave it. Auto: the level puts none here. Enter applies the value.");

    const bool point = tunnelPoint && *tunnelPoint < next.points.size();
    if (point) {
        auto& p = next.points[*tunnelPoint];
        char title[48];
        std::snprintf(title, sizeof title, "POINT %zu", *tunnelPoint + 1);
        section(title);
        toolkit::inputNumber("X (m)", p.at.x);
        traceItem("X (m)");
        tip("Enter applies it.");
        toolkit::inputNumber("Y (m)", p.at.y);
        traceItem("Y (m)");
        tip("Enter applies it. Y grows downwards.");
        bool own = p.widthM.has_value();
        if (ImGui::Checkbox("Width override", &own)) {
            p.widthM = own ? std::optional{next.clearWidthM} : std::nullopt;
        }
        traceItem("Width override");
        tip("Give this point a clear width of its own; between points the width changes evenly. Off: the "
            "tunnel's.");
        if (p.widthM) {
            slider("Width (m)", *p.widthM, .5f, 12.f, "The clear width at this point.");
        }
    }
    const bool changed = next != *tunnel;
    if (changed) {
        try {
            editStart = SDL_GetTicksNS();
            session.setBuildingTunnel(next, amending);
            editName = "building tunnel";
            message = "Tunnel updated.";
            dirtyCanvas = true;
        } catch (const std::exception& error) {
            message = error.what();
        }
        amending = ImGui::IsAnyItemActive();
    } else {
        amending = amending && ImGui::IsAnyItemActive();
    }
    if (!changed) {
        inspectWindows(selected, spaceOf(*tunnel));
    }
    if (button("Focus tunnel", "Fit this tunnel in the canvas.")) {
        fit(camera, canvasView, true);
    }
    ImGui::SameLine();
    if (button(point ? "Delete point" : "Delete tunnel",
               point ? "Remove this point of the tunnel. Delete" : "Remove this tunnel. Delete")) {
        action(SDLK_DELETE, camera);
    }
}
} // namespace foundry
