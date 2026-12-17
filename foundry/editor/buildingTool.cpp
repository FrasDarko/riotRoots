/// @file
/// @brief The Building tool: rooms of cast buildings (riot/procgen/buildings) drawn, moved and resized as
/// rectangles with the rules of every rectangle tool (editing/boxEditing), the buildings drawn in depth
/// in the level's view, and the inspector's Buildings tab.
#include "editing/boxEditing.hpp"
#include "editor/levelEditor.hpp"
#include "riot/render/painterlyRenderer.hpp"
#include "ui/numericInput.hpp"
#include "ui/workspaceControls.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <imgui.h>

namespace foundry {
namespace {
using riot::WorldPoint;
using riot::organic::Bounds;

constexpr SDL_Color roomColour{150, 205, 168, 255}, chosenColour{255, 213, 128, 255},
    snapColour{100, 210, 247, 255};

double area(const Bounds& b) {
    return (b.right - b.left) * (b.bottom - b.top);
}
bool hasArea(const Bounds& b) {
    return b.right - b.left >= riot::minimumPointSpacingM && b.bottom - b.top >= riot::minimumPointSpacingM;
}
Bounds spanned(WorldPoint a, WorldPoint b) {
    return {std::min(a.x, b.x), std::max(a.x, b.x), std::min(a.y, b.y), std::max(a.y, b.y)};
}
} // namespace

bool LevelEditor::buildingGesture() const {
    if (tool == Tool::Building && kind != Kind::BuildingRoom) {
        return true; // a room is drawn, or about to be: its first corner snaps too
    }
    return dragging && kind == Kind::BuildingRoom && group.size() <= 1 &&
           (tool == Tool::Building || tool == Tool::Select);
}

bool LevelEditor::pickBuildingRoom(WorldPoint point, double tolerance, const riot::organic::Id& previous) {
    const riot::buildings::Room* best = nullptr;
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
    if (!best) {
        return false;
    }
    selected = best->id;
    kind = Kind::BuildingRoom;
    resizeEdges = edgesNear(best->bounds, point, tolerance);
    origin = pointer = point;
    dragging = true;
    // The Building tool keeps its own tab in front: it shows the room too.
    (tool == Tool::Building ? focusBuildings : focusSelection) = true;
    dirtyCanvas = true;
    return true;
}

void LevelEditor::followBuildingGesture(WorldPoint& point, double reach, bool bypass) {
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
    draftCast = riot::buildings::generate(rooms, doc.buildingStyle);
}

void LevelEditor::finishBuildingGesture(WorldPoint point) {
    auto next = roomDraft;
    roomDraft.reset();
    draftCast.clear();
    dirtyCanvas = true;
    if (kind == Kind::BuildingRoom) {
        const auto& rooms = session.document().buildingRooms;
        const auto room = std::ranges::find(rooms, selected, &riot::buildings::Room::id);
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

void LevelEditor::drawBuildings(SDL_Renderer* renderer, const riot::Camera& camera,
                                const riot::Viewport& view) {
    const auto& doc = session.document();
    const MeshKey key{session.currentRevision(), roomDraft, visibleView()};
    if (meshKey != key) {
        const auto& shown = roomDraft ? draftCast : session.buildings();
        buildingMesh = riot::buildings::extrude(shown, doc.buildingStyle, key.view);
        meshKey = key;
    }
    if (buildingMesh.vertices.empty()) {
        return;
    }
    const auto sun = riot::paint::sunlight(key.view);
    std::vector<SDL_Vertex> vertices;
    vertices.reserve(buildingMesh.vertices.size());
    for (const auto& v : buildingMesh.vertices) {
        const auto at = camera.project({v.x, v.y}, view);
        const auto rgb = riot::buildings::neutralColour(v, sun);
        vertices.push_back({{float(at.x), float(at.y)}, {rgb[0], rgb[1], rgb[2], 1}, {0, 0}});
    }
    checkSdl(SDL_RenderGeometry(renderer, nullptr, vertices.data(), int(vertices.size()), nullptr, 0),
             "Draw the buildings");
}

void LevelEditor::drawBuildingGuides(SDL_Renderer* renderer, const riot::Camera& camera,
                                     const riot::Viewport& view, float scale) {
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
}

void LevelEditor::inspectBuildingRoom(riot::Camera& camera) {
    const auto& rooms = session.document().buildingRooms;
    const auto room = std::ranges::find(rooms, selected, &riot::buildings::Room::id);
    if (room == rooms.end()) {
        return;
    }
    section("BUILDING ROOM");
    value("ID", riot::idText(room->id));
    auto b = room->bounds;
    ImGui::Text("Size   %.2f x %.2f m", b.right - b.left, b.bottom - b.top);
    const auto before = b;
    // The floor is the room's lower edge: characters walk on it.
    const std::pair<const char*, double*> fields[] = {
        {"Left (m)", &b.left}, {"Right (m)", &b.right}, {"Ceiling (m)", &b.top}, {"Floor (m)", &b.bottom}};
    for (const auto& [label, field] : fields) {
        inputNumber(label, *field);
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
    }
    if (button("Focus room", "Fit this room in the canvas.")) {
        fit(camera, canvasView, true);
    }
    ImGui::SameLine();
    if (button("Delete room", "Remove this room; the rooms around it are cast again. Delete")) {
        action(SDLK_DELETE, camera);
    }
}

void LevelEditor::inspectBuildings(riot::Camera& camera) {
    const auto& doc = session.document();
    const auto& cast = session.buildings();
    section("ROOMS");
    if (doc.buildingRooms.empty()) {
        ImGui::TextWrapped(
            "Choose the Building tool (B) and drag a rectangle to draw a room. Rooms that share "
            "part of an edge are cast as one building.");
    } else {
        ImGui::Text("%zu rooms in %zu buildings", doc.buildingRooms.size(), cast.size());
    }
    for (const auto& room : doc.buildingRooms) {
        const auto& b = room.bounds;
        char label[160];
        std::snprintf(label, sizeof label, "%s   %.1f x %.1f m###%s", doc.ownerName(room.id).c_str(),
                      b.right - b.left, b.bottom - b.top, riot::idText(room.id).c_str());
        if (option(label, "Select this room.", room.id == selected)) {
            cancelGesture();
            selected = room.id;
            kind = Kind::BuildingRoom;
            group.clear();
            fieldSelection.clear();
            selectedVertex.reset();
            dirtyCanvas = true;
        }
    }
    if (kind == Kind::BuildingRoom) {
        inspectBuildingRoom(camera);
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
    slider("Wall (m)", style.wallM, .1f, 2.f,
           "How thick every wall, floor, deck and roof is. A wall between two rooms is one wall.");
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
    slider("Bevel (m)", style.bevelM, 0.f, .3f, "The bevel along the edges of the front cross-section.");
    auto seed = style.seed;
    if (inputNumber("Seed", seed)) {
        style.seed = seed;
    }
    traceItem("Seed");
    tip("Varies how far each side swells and where. Enter applies it.");
    if (button("Restore defaults", "Cast the buildings as a new level does.",
               style != riot::buildings::Style{}, "The buildings are cast as a new level does.")) {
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
        ImGui::TextDisabled("%zu triangles drawn", buildingMesh.vertices.size() / 3);
    }
}
} // namespace foundry
