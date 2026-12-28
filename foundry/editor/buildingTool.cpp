/// @file
/// @brief The Building tool: rooms of cast buildings (prkos/procgen/buildings) drawn, moved and resized as
/// rectangles with the rules of every rectangle tool (editing/boxEditing), their openings moved, resized,
/// closed and added, the buildings drawn in depth in the level's view, and the inspector's Buildings tab.
#include "editing/boxEditing.hpp"
#include "editor/levelEditor.hpp"
#include "prkos/procgen/buildings/terrainCut.hpp"
#include "prkos/render/buildingVertices.hpp"
#include "toolkit/numericInput.hpp"
#include "ui/workspaceControls.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <imgui.h>

namespace foundry {
namespace {
using prkos::Bounds;
using prkos::WorldPoint;

constexpr SDL_Color roomColour{150, 205, 168, 255}, chosenColour{255, 213, 128, 255},
    snapColour{100, 210, 247, 255}, proposedColour{120, 190, 255, 255}, decidedColour{240, 150, 90, 255},
    closedColour{150, 150, 150, 255}, previewColour{140, 255, 160, 255}, blockedColour{235, 96, 96, 255};
using prkos::buildings::OpeningKind;
using prkos::buildings::Wall;

double area(const Bounds& b) {
    return (b.right - b.left) * (b.bottom - b.top);
}
bool hasArea(const Bounds& b) {
    return b.right - b.left >= prkos::minimumPointSpacingM && b.bottom - b.top >= prkos::minimumPointSpacingM;
}
Bounds spanned(WorldPoint a, WorldPoint b) {
    return {std::min(a.x, b.x), std::max(a.x, b.x), std::min(a.y, b.y), std::max(a.y, b.y)};
}
// Whether an opening's track runs up a wall or a partition, rather than along a deck, a roof or a floor.
bool upright(const prkos::buildings::Opening& opening) {
    return opening.kind == OpeningKind::Passage ||
           (opening.kind == OpeningKind::Entrance &&
            (opening.wall == Wall::Left || opening.wall == Wall::Right));
}
// The place of an opening: what it goes through, nothing decided.
prkos::buildings::Opening placeOf(const prkos::buildings::Opening& opening) {
    return {opening.kind, opening.room, opening.other, opening.wall};
}
// What the designer decided at an opening's place, or the bare place.
prkos::buildings::Opening decision(const prkos::LevelDocument& doc, const prkos::buildings::Opening& place) {
    const auto it =
        std::ranges::find_if(doc.buildingOpenings, [&](const auto& o) { return o.samePlace(place); });
    return it == doc.buildingOpenings.end() ? placeOf(place) : *it;
}
// Keep `opening` as the designer's decision at its place; one that only restates a proposal is forgotten.
void decide(foundry::EditSession& session, const prkos::buildings::Opening& opening, bool proposed) {
    if (proposed && opening == placeOf(opening)) {
        session.clearBuildingOpening(opening);
    } else {
        session.setBuildingOpening(opening);
    }
}
// The decisions with `opening` in place of the one at its place.
std::vector<prkos::buildings::Opening> decidedWith(const prkos::LevelDocument& doc,
                                                   const prkos::buildings::Opening& opening) {
    auto openings = doc.buildingOpenings;
    const auto it = std::ranges::find_if(openings, [&](const auto& o) { return o.samePlace(opening); });
    if (it == openings.end()) {
        openings.push_back(opening);
    } else {
        *it = opening;
    }
    return openings;
}
} // namespace

bool LevelEditor::buildingGesture() const {
    if (windowGrab) {
        return dragging && (tool == Tool::Building || tool == Tool::Select);
    }
    if (tunnelGrab || platformGrab || lampGrab) {
        return dragging && (tool == Tool::Building || tool == Tool::Select);
    }
    if (chosenOpening) {
        return tool == Tool::Building || (dragging && tool == Tool::Select);
    }
    if (tool == Tool::Building && buildingMode != BuildingMode::Room) {
        return true; // a tunnel's or a platform's point snaps before the click, an opening shows before it
    }
    if (tool == Tool::Building && kind != Kind::BuildingRoom) {
        return true; // a room is drawn, or about to be: its first corner snaps too
    }
    return dragging && kind == Kind::BuildingRoom && group.size() <= 1 &&
           (tool == Tool::Building || tool == Tool::Select);
}

const prkos::buildings::Cut* LevelEditor::chosenCut() const {
    if (!chosenOpening) {
        return nullptr;
    }
    for (const auto& building : session.buildings()) {
        for (const auto& cut : building.openings) {
            if (cut.opening.samePlace(*chosenOpening)) {
                return &cut;
            }
        }
    }
    return nullptr;
}

const prkos::buildings::Cut* LevelEditor::openingAt(WorldPoint point, double tolerance) const {
    const prkos::buildings::Cut* best = nullptr;
    for (const auto& building : session.buildings()) {
        for (const auto& cut : building.openings) {
            const auto& b = cut.box;
            if (point.x >= b.left - tolerance && point.x <= b.right + tolerance &&
                point.y >= b.top - tolerance && point.y <= b.bottom + tolerance &&
                (!best || area(b) < area(best->box))) {
                best = &cut;
            }
        }
    }
    return best;
}

bool LevelEditor::pickBuildingOpening(WorldPoint point, double tolerance) {
    chosenOpening.reset();
    chosenWindow.reset();
    openingDraft.reset();
    if (!overlays && tool != Tool::Building) {
        return false; // not shown
    }
    const auto* best = openingAt(point, tolerance);
    if (!best) {
        return false;
    }
    chosenOpening = placeOf(best->opening);
    const auto& b = best->box;
    // An end grabbed resizes the opening, anywhere else moves it along its track.
    openingEnds = upright(best->opening) ? (std::abs(point.y - b.bottom) <= tolerance ? 1
                                            : std::abs(point.y - b.top) <= tolerance  ? 2
                                                                                      : 0)
                                         : (std::abs(point.x - b.left) <= tolerance    ? 1
                                            : std::abs(point.x - b.right) <= tolerance ? 2
                                                                                       : 0);
    origin = pointer = point;
    dragging = true;
    focusBuildings = true;
    dirtyCanvas = true;
    message = "Opening chosen. Drag it along its wall, or an end to resize it; Delete closes it.";
    return true;
}

std::optional<LevelEditor::OpeningAdd> LevelEditor::openingToAdd(WorldPoint point, double tolerance) const {
    const auto& doc = session.document();
    if (placesRevision != session.currentRevision()) {
        places = prkos::buildings::openingPlaces(doc.buildingRooms, doc.buildingStyle, doc.buildingTunnels);
        placesRevision = session.currentRevision();
    }
    const prkos::buildings::Cut* best = nullptr;
    double nearest = tolerance;
    for (const auto& place : places) {
        const auto& t = place.track;
        const double d = std::hypot(std::max({t.left - point.x, point.x - t.right, 0.}),
                                    std::max({t.top - point.y, point.y - t.bottom, 0.}));
        if (d <= nearest) {
            nearest = d;
            best = &place;
        }
    }
    if (!best) {
        return std::nullopt;
    }
    OpeningAdd add{placeOf(best->opening), std::nullopt, false, false};
    for (const auto& building : session.buildings()) {
        for (const auto& cut : building.openings) {
            if (cut.opening.samePlace(add.place)) {
                // Already there: a closed one opens again where it was; an open one is chosen.
                if (cut.opening.closed) {
                    auto opened = decision(doc, add.place);
                    opened.closed = false;
                    add.decision = opened;
                    add.proposed = cut.proposed;
                    add.reopen = true;
                }
                return add;
            }
        }
    }
    // Centred on the point where the track allows: a passage clicked near its floor starts there.
    auto opening = add.place;
    const auto& t = best->track;
    const double size = *best->opening.size;
    opening.at = std::max(0., upright(opening) ? t.bottom - point.y - size / 2 : point.x - t.left - size / 2);
    add.decision = opening;
    return add;
}

void LevelEditor::previewOpening(WorldPoint point, double tolerance) {
    // Over an opening a click chooses it: nothing to show.
    auto next = openingAt(point, tolerance) ? std::nullopt : openingToAdd(point, tolerance);
    if (next == openingPreview) {
        return;
    }
    openingPreview = std::move(next);
    dirtyCanvas = true;
    draftCast = {};
    if (openingPreview && openingPreview->decision) {
        const auto& doc = session.document();
        draftCast = session.draftBuildings(doc.buildingRooms, decidedWith(doc, *openingPreview->decision),
                                           doc.buildingTunnels, doc.buildingPlatforms);
    }
}

bool LevelEditor::addBuildingOpening(WorldPoint point, double tolerance) {
    const auto add = openingToAdd(point, tolerance);
    if (!add) {
        return false;
    }
    chosenOpening = add->place;
    openingEnds = 0;
    focusBuildings = true;
    inspector = true;
    if (add->decision) {
        decide(session, *add->decision, add->proposed);
        editName = "building opening";
        message = add->reopen
                      ? "Opening opened again."
                      : "Opening added. Drag it along its wall, or an end to resize it; Delete removes it.";
    }
    return true;
}

void LevelEditor::followOpeningGesture(WorldPoint point, bool bypass) {
    const auto* cut = chosenCut();
    // A press only moves the opening once the pointer moves: a click chooses it.
    if (!cut || !ImGui::IsMouseDragging(ImGuiMouseButton_Left, 1.f)) {
        return;
    }
    const bool vertical = upright(cut->opening);
    const auto& t = cut->track;
    const double length = vertical ? t.bottom - t.top : t.right - t.left;
    const double along = vertical ? origin.y - point.y : point.x - origin.x;
    double start = *cut->opening.at, end = start + *cut->opening.size;
    if (openingEnds != 2) {
        start += along;
    }
    if (openingEnds != 1) {
        end += along;
    }
    if (roomSnap && !bypass) {
        // The end that moves lands on a tenth of a metre; a moved opening keeps its length.
        constexpr double stepM = .1;
        const double size = end - start;
        if (openingEnds == 2) {
            end = stepM * std::round(end / stepM);
        } else {
            start = stepM * std::round(start / stepM);
            end = openingEnds == 0 ? start + size : end;
        }
    }
    // Inside the track and at least half a metre long; moving keeps the length, an end stops at the other.
    const double shortest = std::min(.5, length);
    if (openingEnds == 1) {
        start = std::clamp(start, 0., std::max(0., end - shortest));
    } else if (openingEnds == 2) {
        end = std::clamp(end, std::min(start + shortest, length), length);
    } else {
        start = std::clamp(start, 0., length - (end - start));
        end = start + *cut->opening.size;
    }
    auto next = decision(session.document(), *chosenOpening);
    next.at = start;
    next.size = end - start;
    if (openingDraft == next) {
        return;
    }
    openingDraft = next;
    dirtyCanvas = true;
    const auto& doc = session.document();
    draftCast = session.draftBuildings(doc.buildingRooms, decidedWith(doc, next), doc.buildingTunnels,
                                       doc.buildingPlatforms);
}

void LevelEditor::finishOpeningGesture() {
    auto next = openingDraft;
    openingDraft.reset();
    draftCast = {};
    dirtyCanvas = true;
    const auto* cut = chosenCut();
    if (!next || !cut || (cut->opening.at == next->at && cut->opening.size == next->size)) {
        return; // a click chooses
    }
    const bool moved = openingEnds == 0;
    session.setBuildingOpening(*next);
    editName = "building opening";
    message = moved ? "Opening moved." : "Opening resized.";
}

void LevelEditor::deleteBuildingOpening() {
    const auto* cut = chosenCut();
    if (!cut) {
        chosenOpening.reset();
        message = "Choose an opening to close.";
        return;
    }
    editName = "building opening";
    if (cut->proposed) {
        // A proposal would come back: it stays, shut.
        auto shut = decision(session.document(), *chosenOpening);
        shut.closed = true;
        session.setBuildingOpening(shut);
        message = "Opening closed. Open it again in the Buildings tab.";
        return;
    }
    session.clearBuildingOpening(*chosenOpening);
    chosenOpening.reset();
    message = "Opening removed.";
}

bool LevelEditor::pickBuildingRoom(WorldPoint point, double tolerance, const prkos::Id& previous) {
    if (pickBuildingOpening(point, tolerance)) {
        return true;
    }
    const prkos::buildings::Room* best = nullptr;
    for (const auto& room : session.document().buildingRooms) {
        const auto b = room.bounds;
        if (point.x < b.left - tolerance || point.x > b.right + tolerance || point.y < b.top - tolerance ||
            point.y > b.bottom + tolerance) {
            continue;
        }
        if (room.id == previous && edgesNear(b, point, tolerance)) {
            best = &room; // an edge shared with a neighbour resizes the room being edited
            break;
        }
        if (!best || area(b) < area(best->bounds)) {
            best = &room;
        }
    }
    // A room's edge before a window's that lies along it.
    const unsigned edges = best ? edgesNear(best->bounds, point, tolerance) : 0;
    if (edges == 0 && pickBuildingWindow(point, tolerance, false)) {
        return true;
    }
    chosenWindow.reset();
    if (!best) {
        return false;
    }
    selected = best->id;
    kind = Kind::BuildingRoom;
    resizeEdges = edges;
    origin = pointer = roomPressed = point;
    dragging = true;
    // The Building tool keeps its own tab in front: it shows the room too.
    (tool == Tool::Building ? focusBuildings : focusSelection) = true;
    dirtyCanvas = true;
    return true;
}

void LevelEditor::followBuildingGesture(WorldPoint& point, double reach, double tolerance, bool bypass) {
    if (windowGrab) {
        followWindowGesture(point, reach, bypass);
        return;
    }
    if (tunnelGrab || (tool == Tool::Building && buildingMode == BuildingMode::Tunnel)) {
        followTunnelGesture(point, reach, bypass);
        return;
    }
    if (platformGrab || (tool == Tool::Building && buildingMode == BuildingMode::Platform)) {
        followPlatformGesture(point, reach, bypass);
        return;
    }
    if (lampGrab || (tool == Tool::Building && buildingMode == BuildingMode::Lamp)) {
        followLampGesture(point);
        return;
    }
    if (chosenOpening && dragging) {
        followOpeningGesture(point, bypass);
        return;
    }
    if (tool == Tool::Building && buildingMode == BuildingMode::Opening) {
        previewOpening(point, tolerance);
        return;
    }
    if (chosenOpening) {
        return;
    }
    const auto& doc = session.document();
    std::optional<Bounds> moved;
    std::vector<Bounds> peers;
    for (const auto& room : doc.buildingRooms) {
        if (kind == Kind::BuildingRoom && room.id == selected) {
            moved = room.bounds;
        } else {
            peers.push_back(room.bounds);
        }
    }
    if (kind == Kind::BuildingRoom && !moved) {
        return;
    }
    snapBoxPointer(point, reach, bypass, moved, peers);
    // A press on a room only moves it once the pointer moves: a click selects.
    if (!dragging || (moved && !ImGui::IsMouseDragging(ImGuiMouseButton_Left, 1.f))) {
        return;
    }
    const Bounds next = moved ? dragBox(*moved, resizeEdges, {point.x - origin.x, point.y - origin.y})
                              : spanned(origin, point);
    if (roomDraft == next) {
        return;
    }
    roomDraft = next;
    dirtyCanvas = true;
    // The buildings as they would be: the room in a gesture where it would go, left out while it has no
    // area, as the generator leaves it out.
    auto rooms = doc.buildingRooms;
    if (moved) {
        std::erase_if(rooms, [&](const auto& room) { return room.id == selected && !hasArea(next); });
        for (auto& room : rooms) {
            if (room.id == selected) {
                room.bounds = next;
            }
        }
    } else if (hasArea(next)) {
        // With the identifier the room will get, so that its cast shape does not change when it is added.
        auto copy = doc;
        rooms.push_back({copy.allocateId("room"), next});
    }
    draftCast =
        session.draftBuildings(rooms, doc.buildingOpenings, doc.buildingTunnels, doc.buildingPlatforms);
}

void LevelEditor::finishBuildingGesture(WorldPoint point) {
    if (windowGrab) {
        finishWindowGesture();
        return;
    }
    if (tunnelGrab) {
        finishTunnelGesture();
        return;
    }
    if (platformGrab) {
        finishPlatformGesture();
        return;
    }
    if (lampGrab) {
        finishLampGesture();
        return;
    }
    if (chosenOpening) {
        finishOpeningGesture();
        return;
    }
    auto next = roomDraft;
    roomDraft.reset();
    draftCast = {};
    dirtyCanvas = true;
    if (kind == Kind::BuildingRoom) {
        const auto& rooms = session.document().buildingRooms;
        const auto room = std::ranges::find(rooms, selected, &prkos::buildings::Room::id);
        if (room == rooms.end() || !next || *next == room->bounds) {
            return;
        }
        session.setBuildingRoom(selected, *next);
        editName = "building room";
        message = resizeEdges ? "Room resized." : "Room moved.";
        return;
    }
    if (!next) {
        next = spanned(origin, point);
    }
    if (!hasArea(*next)) {
        selected.clear();
        kind = Kind::None;
        message = "Drag across to draw a room.";
        return;
    }
    selected = session.addBuildingRoom(*next);
    kind = Kind::BuildingRoom;
    resizeEdges = 0;
    focusBuildings = true;
    inspector = true;
    editName = "building room";
    message = "Room drawn. Rooms that share an edge are cast as one building.";
}

void LevelEditor::drawBuildings(SDL_Renderer* renderer, const prkos::Camera& camera,
                                const prkos::Viewport& view, bool behind) {
    const auto& doc = session.document();
    const MeshKey key{session.castRevision(),
                      roomDraft,
                      openingDraft,
                      openingPreview ? openingPreview->decision : std::nullopt,
                      windowDraft,
                      tunnelPreview,
                      platformPreview,
                      lampDraft,
                      visibleView(),
                      lampView};
    if (meshKey != key) {
        const auto& shown = shownBuildings();
        const auto verticesIn = [&](const prkos::buildings::Mesh& mesh) {
            auto vertices = prkos::paint::buildingVertices(mesh);
            prkos::paint::showFittings(vertices, lampView);
            return std::make_shared<const std::vector<prkos::paint::BuildingVertex>>(std::move(vertices));
        };
        auto meshes = extruder.layers(shown, doc.buildingStyle, key.view);
        buildingMesh = std::move(meshes.front);
        hiddenMesh = std::move(meshes.behind);
        meshKey = key;
        buildingVertices = nullptr;
        hiddenVertices = hiddenMesh.vertices.empty() ? nullptr : verticesIn(hiddenMesh);
        buildingGlass = prkos::paint::glassVertices(buildingMesh);
        hiddenGlass = prkos::paint::glassVertices(hiddenMesh);
        auto cut = cutCache.field(shown, doc.buildingStyle);
        buildingCut =
            cut.empty() ? nullptr : std::make_shared<const prkos::buildings::CutField>(std::move(cut));
    }
    if (!buildingMesh.vertices.empty() && (!buildingVertices || verticesOf != traces.get())) {
        // For the material renderer: the same triangles, with what settled on them when the last finished
        // traces are those of this mesh.
        verticesOf = traces.get();
        auto vertices = traces && traces->contact && traces->mesh == buildingMesh
                            ? prkos::paint::buildingVertices(buildingMesh, traces->shell)
                            : prkos::paint::buildingVertices(buildingMesh);
        prkos::paint::showFittings(vertices, lampView);
        buildingVertices =
            std::make_shared<const std::vector<prkos::paint::BuildingVertex>>(std::move(vertices));
    }
    const auto& mesh = behind ? hiddenMesh : buildingMesh;
    if (mesh.vertices.empty() || (behind ? hiddenPainted : buildingsPainted)) {
        return;
    }
    const auto sun = prkos::paint::sunlight(key.view);
    std::vector<SDL_Vertex> vertices;
    vertices.reserve(mesh.vertices.size());
    for (const auto& v : mesh.vertices) {
        const auto at = camera.project({v.x, v.y}, view);
        const auto rgb = prkos::buildings::neutralColour(v, sun);
        vertices.push_back({{float(at.x), float(at.y)}, {rgb[0], rgb[1], rgb[2], 1}, {0, 0}});
    }
    checkSdl(SDL_RenderGeometry(renderer, nullptr, vertices.data(), int(vertices.size()), nullptr, 0),
             "Draw the buildings");
}

void LevelEditor::drawBuildingGuides(SDL_Renderer* renderer, const prkos::Camera& camera,
                                     const prkos::Viewport& view, float scale) {
    auto line = [&](WorldPoint a, WorldPoint b) {
        const auto p = camera.project(a, view), q = camera.project(b, view);
        checkSdl(SDL_RenderLine(renderer, float(p.x), float(p.y), float(q.x), float(q.y)), "Draw a room");
    };
    auto box = [&](const Bounds& b, bool corners) {
        line({b.left, b.top}, {b.right, b.top});
        line({b.right, b.top}, {b.right, b.bottom});
        line({b.right, b.bottom}, {b.left, b.bottom});
        line({b.left, b.bottom}, {b.left, b.top});
        if (corners) {
            const double r = 5 * scale / camera.pixelsPerMeter(view);
            for (const double x : {b.left, b.right}) {
                for (const double y : {b.top, b.bottom}) {
                    line({x - r, y}, {x + r, y});
                    line({x, y - r}, {x, y + r});
                }
            }
        }
    };
    for (const auto& room : session.document().buildingRooms) {
        const bool current = room.id == selected || group.contains(room.id);
        if (current && roomDraft) {
            continue; // drawn where it would go, below
        }
        if (overlays || current) {
            color(renderer, current ? chosenColour : roomColour);
            box(room.bounds, room.id == selected);
        }
    }
    // Openings: proposed, decided by the designer, closed; the chosen one with ticks at its ends.
    if (overlays || tool == Tool::Building || chosenOpening) {
        const auto& shown = shownBuildings();
        const double tick = 5 * scale / camera.pixelsPerMeter(view);
        for (const auto& building : shown) {
            for (const auto& cut : building.openings) {
                const bool chosen = chosenOpening && cut.opening.samePlace(*chosenOpening);
                const bool previewed = openingPreview && cut.opening.samePlace(openingPreview->place);
                color(renderer, previewed            ? previewColour
                                : chosen             ? chosenColour
                                : cut.opening.closed ? closedColour
                                : cut.blocked        ? blockedColour
                                : cut.authored       ? decidedColour
                                                     : proposedColour);
                const auto& b = cut.box;
                box(b, false);
                if (previewed) {
                    // What the click will do, by the opening.
                    const auto& o = cut.opening;
                    const char* name = o.kind == OpeningKind::Passage ? "passage"
                                       : o.kind == OpeningKind::Hatch ? "hatch"
                                       : o.wall == Wall::Roof         ? "entrance through the roof"
                                       : o.wall == Wall::Floor        ? "entrance through the floor"
                                                                      : "entrance";
                    const std::string text =
                        !openingPreview->decision ? std::string("click chooses this ") + name
                        : openingPreview->reopen  ? std::string("click opens this ") + name + " again"
                                                  : std::string("click adds a ") + name;
                    auto at = camera.project({b.right, b.top}, view);
                    at.x += 8 * scale;
                    at.y -= 18 * scale;
                    canvasNotes.push_back({at, text, previewColour});
                    // A second outline inside the first, so that the opening to come stands out.
                    const double inset = 2 * scale / camera.pixelsPerMeter(view);
                    box({b.left + inset, b.right - inset, b.top + inset, b.bottom - inset}, false);
                }
                if (cut.opening.closed) {
                    line({b.left, b.top}, {b.right, b.bottom});
                    line({b.right, b.top}, {b.left, b.bottom});
                }
                if (chosen) {
                    const bool vertical = upright(cut.opening);
                    for (const double end :
                         vertical ? std::array{b.top, b.bottom} : std::array{b.left, b.right}) {
                        if (vertical) {
                            line({b.left - tick, end}, {b.right + tick, end});
                        } else {
                            line({end, b.top - tick}, {end, b.bottom + tick});
                        }
                    }
                }
            }
        }
    }
    if (roomDraft) {
        color(renderer, chosenColour);
        box(*roomDraft, true);
        color(renderer, snapColour);
        if (snapX) {
            line({*snapX, roomDraft->top - .3}, {*snapX, roomDraft->bottom + .3});
        }
        if (snapY) {
            line({roomDraft->left - .3, *snapY}, {roomDraft->right + .3, *snapY});
        }
    }
    drawWindowGuides(renderer, camera, view, scale);
    drawTunnelGuides(renderer, camera, view, scale);
    drawPlatformGuides(renderer, camera, view, scale);
    drawLampGuides(renderer, camera, view, scale);
}

void LevelEditor::inspectBuildingRoom(prkos::Camera& camera) {
    const auto& rooms = session.document().buildingRooms;
    const auto room = std::ranges::find(rooms, selected, &prkos::buildings::Room::id);
    if (room == rooms.end()) {
        return;
    }
    section("BUILDING ROOM");
    value("ID", prkos::idText(room->id));
    auto b = room->bounds;
    ImGui::Text("Size   %.2f x %.2f m", b.right - b.left, b.bottom - b.top);
    const auto before = b;
    // The floor is the room's lower edge: characters walk on it.
    const std::pair<const char*, double*> fields[] = {
        {"Left (m)", &b.left}, {"Right (m)", &b.right}, {"Ceiling (m)", &b.top}, {"Floor (m)", &b.bottom}};
    for (const auto& [label, field] : fields) {
        toolkit::inputNumber(label, *field);
        traceItem(label);
        tip("Enter applies the value. The floor is where characters walk; Y grows downwards.");
    }
    if (b != before) {
        try {
            editStart = SDL_GetTicksNS();
            const auto id = room->id; // the edit replaces the room it refers to
            session.setBuildingRoom(id, b);
            editName = "building room";
            message = "Room updated.";
        } catch (const std::exception& error) {
            message = error.what();
        }
        return; // the room was replaced
    }
    bool masking = room->terrainMasking;
    if (ImGui::Checkbox("Terrain masking##room", &masking)) {
        editStart = SDL_GetTicksNS();
        const auto id = room->id;
        session.setBuildingRoomMasking(id, masking);
        editName = "building room";
        message = masking ? "Room set into the terrain." : "The rock stays whole over the room.";
        dirtyCanvas = true;
        return;
    }
    traceItem("Terrain masking##room");
    tip("Set the room into the terrain where it lies in it: its envelope, the space inside and all, takes "
        "the rock. Off: the rock stays whole over it, it is drawn behind the rock and makes no space in it.");
    constexpr int unsaid = -1;
    int orbs = room->inhabitants.value_or(unsaid);
    if (toolkit::inputNumber("Orbs per room##room", orbs, std::optional<int>{unsaid})) {
        try {
            editStart = SDL_GetTicksNS();
            const auto id = room->id;
            session.setBuildingRoomInhabitants(id, orbs == unsaid ? std::nullopt : std::optional<int>{orbs});
            editName = "building room";
            message = "Room updated.";
        } catch (const std::exception& error) {
            message = error.what();
        }
        return;
    }
    traceItem("Orbs per room##room");
    tip("How many pollen orbs live in this room: so many when the level starts, and never more, however "
        "they divide. Auto: the level puts none here. Enter applies the value.");
    // Its windows are in the rear wall, the room's own part of it.
    inspectWindows(selected, b);
    if (button("Focus room", "Fit this room in the canvas.")) {
        fit(camera, canvasView, true);
    }
    ImGui::SameLine();
    if (button("Delete room", "Remove this room; the rooms around it are cast again. Delete")) {
        action(SDLK_DELETE, camera);
    }
}

void LevelEditor::inspectBuildings(prkos::Camera& camera) {
    const auto& doc = session.document();
    const auto& cast = session.buildings();
    section("ROOMS");
    if (doc.buildingRooms.empty() && doc.buildingTunnels.empty() && doc.buildingPlatforms.empty()) {
        ImGui::TextWrapped(
            "Choose the Building tool (B) and drag a rectangle to draw a room. Rooms that share "
            "part of an edge are cast as one building. Press B again for openings, again for "
            "tunnels, again for platforms and again for lamps.");
    } else {
        ImGui::Text("%zu rooms, %zu tunnels and %zu platforms in %zu buildings", doc.buildingRooms.size(),
                    doc.buildingTunnels.size(), doc.buildingPlatforms.size(), cast.size());
    }
    for (const auto& room : doc.buildingRooms) {
        const auto& b = room.bounds;
        char label[160];
        std::snprintf(label, sizeof label, "%s   %.1f x %.1f m###%s", prkos::idText(room.id).c_str(),
                      b.right - b.left, b.bottom - b.top, prkos::idText(room.id).c_str());
        if (option(label, "Select this room.", room.id == selected)) {
            cancelGesture();
            chosenOpening.reset();
            chosenWindow.reset();
            selected = room.id;
            kind = Kind::BuildingRoom;
            group.clear();
            dirtyCanvas = true;
        }
    }
    if (kind == Kind::BuildingRoom) {
        inspectBuildingRoom(camera);
    }
    if (!doc.buildingTunnels.empty()) {
        section("TUNNELS");
    }
    for (const auto& tunnel : doc.buildingTunnels) {
        double length = 0;
        for (size_t k = 1; k < tunnel.points.size(); ++k) {
            const auto a = tunnel.points[k - 1].at, b = tunnel.points[k].at;
            length += std::hypot(b.x - a.x, b.y - a.y);
        }
        char label[160];
        std::snprintf(label, sizeof label, "%s   %.1f m long###%s", prkos::idText(tunnel.id).c_str(), length,
                      prkos::idText(tunnel.id).c_str());
        if (option(label, "Select this tunnel.", tunnel.id == selected)) {
            cancelGesture();
            chosenOpening.reset();
            chosenWindow.reset();
            selected = tunnel.id;
            kind = Kind::BuildingTunnel;
            tunnelPoint.reset();
            group.clear();
            dirtyCanvas = true;
        }
    }
    if (kind == Kind::BuildingTunnel) {
        inspectBuildingTunnel(camera);
    }
    if (!doc.buildingPlatforms.empty()) {
        section("PLATFORMS");
    }
    for (const auto& platform : doc.buildingPlatforms) {
        double length = 0;
        for (size_t k = 1; k < platform.points.size(); ++k) {
            const auto a = platform.points[k - 1], b = platform.points[k];
            length += std::hypot(b.x - a.x, b.y - a.y);
        }
        char label[160];
        std::snprintf(label, sizeof label, "%s   %.1f m long###%s", prkos::idText(platform.id).c_str(),
                      length, prkos::idText(platform.id).c_str());
        if (option(label, "Select this platform.", platform.id == selected)) {
            cancelGesture();
            chosenOpening.reset();
            chosenWindow.reset();
            selected = platform.id;
            kind = Kind::BuildingPlatform;
            platformPoint.reset();
            group.clear();
            dirtyCanvas = true;
        }
    }
    if (kind == Kind::BuildingPlatform) {
        inspectBuildingPlatform(camera);
    }
    if (!doc.fixtures.empty() || (tool == Tool::Building && buildingMode == BuildingMode::Lamp)) {
        section("LAMPS");
        if (doc.fixtures.empty()) {
            ImGui::TextWrapped("Click near a wall, the ceiling or the floor of a room to hang a lamp there.");
        }
    }
    for (size_t k = 0; k < doc.fixtures.size(); ++k) {
        const auto& lamp = doc.fixtures[k];
        const auto id = prkos::idText(lamp.id);
        const auto label = id + "   in " + prkos::idText(lamp.room) +
                           (session.lamps()[k].problems.empty() ? "" : "   needs work") + "###" + id;
        if (option(label.c_str(), "Select this lamp.", lamp.id == selected)) {
            cancelGesture();
            chosenOpening.reset();
            chosenWindow.reset();
            selected = lamp.id;
            kind = Kind::BuildingLamp;
            lampPart.reset();
            lampRefusal.reset();
            group.clear();
            dirtyCanvas = true;
        }
    }
    if (kind == Kind::BuildingLamp) {
        inspectLamp(camera);
    }
    if (chosenOpening) {
        inspectBuildingOpening();
    }

    section("CASTING");
    auto style = doc.buildingStyle;
    auto slider = [&](const char* label, double& field, float low, float high, const char* hint) {
        float shown = float(field);
        if (ImGui::SliderFloat(label, &shown, low, high, "%.2f")) {
            field = shown;
        }
        traceItem(label);
        tip(hint);
    };
    slider("Wall (m)", style.wallM, .1f, 2.f, "How thick the outer walls, roofs and floor slabs are.");
    slider("Partition (m)", style.partitionM, .1f, 2.f,
           "How thick a partition between two rooms side by side, and a deck between two rooms one above "
           "the other, is. Rooms share one.");
    slider("Rounding", style.rounding, 0.f, .5f,
           "How far the curve of an outer corner runs along its sides, as a share of its room's smaller "
           "side. Small rooms are rounded more, almost into capsules.");
    slider("Largest radius (m)", style.maxRadiusM, 0.f, 10.f,
           "No corner's curve runs further along a side than this.");
    slider("Swell", style.swell, 0.f, .1f,
           "How far each room's free sides bow out, as a share of their length.");
    slider("Largest swell (m)", style.maxSwellM, 0.f, 2.f, "No side bows out further than this.");
    slider("Cell definition", style.cellDefinition, 0.f, 1.f,
           "How much each room shows as a cell of its own. 0 lets the rooms along one side swell as one; 1 "
           "swells each on its own, drawing in where they meet.");
    slider("Joint pinch", style.jointPinch, 0.f, 1.f,
           "How deep a wall or roof draws in where two rooms meet, between their swellings. 1 is as deep as "
           "the smaller swelling, at most 40 % of a wall.");
    slider("Asymmetry", style.asymmetry, 0.f, 1.f,
           "How unlike the sides of one room are: how far each swells and where it peaks.");
    slider("Corner thickening", style.cornerThickening, 0.f, 1.f,
           "How much the structure thickens round its corners and where rooms join; straight walls keep "
           "their thickness. 1 is twice a wall in the middle of a corner.");
    slider("Floor cove (m)", style.coveM, 0.f, 2.f,
           "How far the curve where a floor meets a wall inside a room runs along them.");
    slider("Vault", style.vault, 0.f, .5f,
           "How round the upper corners inside a room are, as a share of its smaller side.");
    slider("Depth (m)", style.depthM, .5f, 20.f, "How far back from the front the buildings reach.");
    slider(
        "Rock contact (m)", style.contactM, 0.f, .5f,
        "How far the rock covers the outer edge of a building set into it, a slab's no more than a quarter "
        "of its thickness; never nearer than 4 cm to the space inside.");
    ImGui::Checkbox("Rounded edges (profile E)", &style.rounded);
    traceItem("Rounded edges (profile E)");
    tip("Round the edges of the front cross-section into the depth, with a cove where the rear wall meets a "
        "floor or a ceiling, jambs in side openings and soft edges round windows. Off: flat faces with a "
        "bevel.");
    ImGui::BeginDisabled(style.rounded);
    slider("Bevel (m)", style.bevelM, 0.f, .3f, "The bevel along the edges of the front cross-section.");
    ImGui::EndDisabled();
    ImGui::BeginDisabled(!style.rounded);
    slider("Rear cove (m)", style.rearCoveM, 0.f, 2.f,
           "How far the cove where the rear wall meets a floor or a ceiling runs along them.");
    slider("Jamb depth (m)", style.jambM, 0.f, 5.f,
           "How far into the depth from the back a side opening's jamb reaches; in front of it the passage "
           "stays free.");
    ImGui::EndDisabled();
    slider("Rib width (m)", style.ribM, .1f, 2.f,
           "How wide the end ribs of the platforms' supports are; the others scale with it.");
    auto seed = style.seed;
    if (toolkit::inputNumber("Seed", seed)) {
        style.seed = seed;
    }
    traceItem("Seed");
    tip("Varies how far each side swells and where. Enter applies it.");

    inspectBuildingMaterial();

    section("OPENINGS");
    auto toggle = [&](const char* label, bool& field, const char* hint) {
        ImGui::Checkbox(label, &field);
        traceItem(label);
        tip(hint);
    };
    toggle("Automatic passages", style.autoPassages,
           "Propose a passage through the partition between rooms side by side, from the higher floor up, "
           "where they have the height for one.");
    toggle("Automatic hatches", style.autoHatches,
           "Propose a hatch through the deck between rooms one above the other.");
    toggle("Automatic entrances", style.autoEntrances,
           "Propose an entrance through an outer wall where ground outside lies within a step of a room's "
           "floor: a walkable surface of the terrain or another roof. Rooms with no such ground "
           "get one where ground lies further below, if any does.");
    slider("Passage height (m)", style.passageHeightM, .5f, 6.f,
           "How tall a passage or an entrance in a wall is. Where less than half a metre would be left "
           "above it, it takes all the height.");
    slider("Passage width (m)", style.passageWidthM, .3f, 6.f, "How wide a hatch or a roof opening is.");
    slider("Opening rounding (m)", style.openingRadiusM, 0.f, 1.f,
           "How far the rounding of an opening's edges runs along them.");
    ImGui::TextDisabled("Double-click a wall, a partition, a deck or a roof to open it.");
    if (button("Restore defaults", "Cast the buildings as a new level does.",
               style != prkos::buildings::Style{}, "The buildings are cast as a new level does.")) {
        style = {};
    }
    if (style != doc.buildingStyle) {
        try {
            editStart = SDL_GetTicksNS();
            session.setBuildingStyle(style, amending);
            editName = "building style";
            message = "Buildings cast again.";
            dirtyCanvas = true;
        } catch (const std::exception& error) {
            message = error.what();
        }
        amending = ImGui::IsAnyItemActive();
    } else {
        amending = amending && ImGui::IsAnyItemActive();
    }
    if (!cast.empty()) {
        ImGui::TextDisabled("%zu triangles drawn",
                            (buildingMesh.vertices.size() + hiddenMesh.vertices.size()) / 3);
    }
}

void LevelEditor::inspectBuildingMaterial() {
    section("MATERIAL");
    const auto& doc = session.document();
    auto material = doc.buildingMaterial;
    if (ImGui::BeginCombo("Palette", prkos::buildings::palettes[material.palette].name.data())) {
        for (std::uint32_t k = 0; k < prkos::buildings::palettes.size(); ++k) {
            const auto& palette = prkos::buildings::palettes[k];
            for (size_t c = 0; c < palette.colours.size(); ++c) {
                const auto& rgb = palette.colours[c];
                ImGui::PushID(int(k * 8 + c));
                ImGui::ColorButton("##colour", {rgb[0] / 255.f, rgb[1] / 255.f, rgb[2] / 255.f, 1},
                                   ImGuiColorEditFlags_NoTooltip | ImGuiColorEditFlags_NoInputs,
                                   {ImGui::GetTextLineHeight(), ImGui::GetTextLineHeight()});
                ImGui::PopID();
                ImGui::SameLine();
            }
            if (ImGui::Selectable(palette.name.data(), k == material.palette)) {
                material.palette = k;
            }
        }
        ImGui::EndCombo();
    }
    traceItem("Palette");
    tip("The colours of the pigment in the ceramic all the level's buildings are cast from.");
    auto seed = material.seed;
    if (toolkit::inputNumber("Pattern seed", seed)) {
        material.seed = seed;
    }
    traceItem("Pattern seed");
    tip("Where the patches of colour lie. Enter applies it.");
    // `low` and `high` are the field's; it is shown in `unit`s. (Clamped as doubles: 1.2f lies above 1.2.)
    const auto slider = [&](const char* label, double& field, double low, double high, const char* hint,
                            double unit = 1) {
        float shown = float(field / unit);
        if (ImGui::SliderFloat(label, &shown, float(low / unit), float(high / unit), "%.2f")) {
            field = std::clamp(shown * unit, low, high);
        }
        traceItem(label);
        tip(hint);
    };
    slider("Patch size (m)", material.patchM, 1, 8,
           "About how far apart patches of one colour lie. Larger ones suit halls and long bridges.");
    slider("Pattern strength", material.strength, 0, 1,
           "How far the other colours stand off the main one. 0 is a ceramic of one colour.");
    slider("Relief", material.relief, 0, 2,
           "How strong all of the surface's relief is: its grain, cells and cracks. Only the light sees it: "
           "the shape stays.");
    slider("Wear", material.wear, 0, 1,
           "How much of the surface is chipped and scratched, more outside and along front edges.");
    slider("Cell size (m)", material.cellM, .6, 1.2,
           "About how far apart the large, shallow cells of the ceramic's skin lie.");
    slider("Cell relief (mm)", material.cellReliefM, 0, .006,
           "How far a cell's inside lies below its border. 0 leaves the skin flat.", .001);
    slider("Crackle size (m)", material.crackleM, .08, .2,
           "About how far apart the fine cracks in the glaze run, where it is crackled.");
    slider(
        "Crackle strength", material.crackleStrength, 0, 2,
        "How deep the cracks are, the fine ones and those along the cells' borders. 0 is an unbroken glaze.");
    slider("Crackle coverage", material.crackleCoverage, 0, 1,
           "How much of the buildings is crackled, in soft zones. Elsewhere only the cells' borders show a "
           "faint crack.");
    if (material != doc.buildingMaterial) {
        try {
            editStart = SDL_GetTicksNS();
            session.setBuildingMaterial(material, amendingMaterial);
            editName = "building material";
            message = "Building material changed.";
            dirtyCanvas = true;
        } catch (const std::exception& error) {
            message = error.what();
        }
        amendingMaterial = ImGui::IsAnyItemActive();
    } else {
        amendingMaterial = amendingMaterial && ImGui::IsAnyItemActive();
    }
}

void LevelEditor::inspectBuildingOpening() {
    const auto* cut = chosenCut();
    if (!cut) {
        chosenOpening.reset();
        return;
    }
    const auto& doc = session.document();
    const auto& o = cut->opening;
    section("OPENING");
    const auto room = prkos::idText(o.room), other = o.other.empty() ? std::string{} : prkos::idText(o.other);
    if (o.kind == OpeningKind::Passage) {
        ImGui::TextWrapped("Passage between %s and %s", room.c_str(), other.c_str());
    } else if (o.kind == OpeningKind::Hatch) {
        ImGui::TextWrapped("Hatch from %s down to %s", room.c_str(), other.c_str());
    } else {
        const char* wall = o.wall == Wall::Left    ? "left wall"
                           : o.wall == Wall::Right ? "right wall"
                           : o.wall == Wall::Roof  ? "roof"
                                                   : "floor";
        if (other.empty()) {
            ImGui::TextWrapped("Entrance into %s through its %s", room.c_str(), wall);
        } else {
            ImGui::TextWrapped("Entrance from %s into %s through its %s", other.c_str(), room.c_str(), wall);
        }
    }
    ImGui::TextDisabled("%s", o.closed         ? "Closed"
                              : !cut->proposed ? "Added by hand"
                              : cut->authored  ? "Proposed, adjusted"
                                               : "Proposed");
    if (cut->blocked) {
        ImGui::TextWrapped(
            "It leads into solid rock: the rock outside is not cut away for it. Close it, move "
            "it, or reach it with a tunnel.");
    }
    const bool vertical = upright(o);
    auto at = *o.at, size = *o.size;
    const char* atLabel = vertical ? "Above its foot (m)" : "From the left (m)";
    const char* sizeLabel = vertical ? "Height (m)" : "Width (m)";
    toolkit::inputNumber(atLabel, at);
    traceItem(atLabel);
    tip(vertical
            ? "How far the opening starts above the foot of its wall; 0 at the floor. Enter applies it."
            : "How far the opening starts from the left end of its deck, roof or floor. Enter applies it.");
    toolkit::inputNumber(sizeLabel, size);
    traceItem(sizeLabel);
    tip("Enter applies it. An opening leaves no piece of structure shorter than half a metre: it runs on to "
        "the end instead.");
    auto next = decision(doc, *chosenOpening);
    if (at != *o.at || size != *o.size) {
        next.at = std::max(0., at);
        next.size = std::max(.1, size);
    }
    if (button(o.closed ? "Open" : "Close", o.closed
                                                ? "Open the structure here again."
                                                : "Shut the opening: the structure stays whole. Delete")) {
        next.closed = !o.closed;
    }
    if (cut->authored && cut->proposed) {
        ImGui::SameLine();
        if (button("Restore proposal", "Forget what was changed here: the opening is as proposed.")) {
            session.clearBuildingOpening(*chosenOpening);
            editName = "building opening";
            message = "Opening as proposed.";
            return;
        }
    }
    if (!cut->proposed) {
        ImGui::SameLine();
        if (button("Remove", "Remove this opening the designer added. Delete")) {
            deleteBuildingOpening();
            return;
        }
    }
    if (next != decision(doc, *chosenOpening)) {
        try {
            editStart = SDL_GetTicksNS();
            decide(session, next, cut->proposed);
            editName = "building opening";
            message = next.closed ? "Opening closed." : "Opening updated.";
            dirtyCanvas = true;
        } catch (const std::exception& error) {
            message = error.what();
        }
    }
}
} // namespace foundry
