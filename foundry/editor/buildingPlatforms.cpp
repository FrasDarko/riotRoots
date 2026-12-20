/// @file
/// @brief The Building tool's Platform mode: building platforms (prkos/procgen/buildings) drawn point by
/// point along their top with the rules of editing/platformEditing, their points and segments dragged with
/// the cast buildings and the supports in outline following live, and the inspector's platform sections.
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
using prkos::buildings::Platform;
using prkos::buildings::SupportMode;

constexpr SDL_Color lineColour{196, 186, 150, 255}, referenceColour{255, 176, 64, 255},
    handleColour{255, 213, 128, 255}, snapColour{100, 210, 247, 255}, unresolvedColour{255, 96, 80, 255};

bool apart(WorldPoint a, WorldPoint b) {
    return std::hypot(a.x - b.x, a.y - b.y) >= prkos::minimumPointSpacingM;
}
double lengthOf(const Platform& platform) {
    double length = 0;
    for (size_t k = 1; k < platform.points.size(); ++k) {
        const auto a = platform.points[k - 1], b = platform.points[k];
        length += std::hypot(b.x - a.x, b.y - a.y);
    }
    return length;
}
} // namespace

const Platform* LevelEditor::selectedPlatform() const {
    if (kind != Kind::BuildingPlatform) {
        return nullptr;
    }
    const auto& platforms = session.document().buildingPlatforms;
    const auto it = std::ranges::find(platforms, selected, &Platform::id);
    return it == platforms.end() ? nullptr : &*it;
}

void LevelEditor::previewPlatform(std::optional<Platform> next) {
    if (next && !next->valid()) {
        next.reset();
    }
    if (next == platformPreview) {
        return;
    }
    platformPreview = std::move(next);
    dirtyCanvas = true;
    draftCast.clear();
    if (!platformPreview) {
        return;
    }
    const auto& doc = session.document();
    auto platforms = doc.buildingPlatforms;
    const auto it = std::ranges::find(platforms, platformPreview->id, &Platform::id);
    if (it == platforms.end()) {
        platforms.push_back(*platformPreview);
    } else {
        *it = *platformPreview;
    }
    draftCast =
        session.draftBuildings(doc.buildingRooms, doc.buildingOpenings, doc.buildingTunnels, platforms);
}

void LevelEditor::pressPlatform(WorldPoint raw, WorldPoint snapped, double tolerance) {
    if (platformDraft) {
        // The first click of a double click placed the last point.
        if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
            finishPlatformDraft();
            return;
        }
        if (!apart(platformDraft->points.back(), snapped)) {
            message = "That is where the last point is. Double-click or Enter finishes the platform.";
            return;
        }
        platformDraft->points.push_back(snapped);
        dirtyCanvas = true;
        message = "Point placed. Double-click or Enter finishes; Backspace takes it back; Esc cancels.";
        return;
    }
    // The selected platform's points are dragged; anywhere else a platform starts.
    if (const auto* platform = selectedPlatform()) {
        const auto part = platformPartAt(*platform, raw, tolerance);
        if (part && part->kind == PlatformPart::Point) {
            platformGrab = part;
            platformPoint = part->index;
            origin = pointer = raw;
            dragging = true;
            dirtyCanvas = true;
            message = "Drag the point to change the top; Delete removes it.";
            return;
        }
    }
    const auto& doc = session.document();
    Platform next;
    // With the identifier it will get, so that its cast does not change when it is added.
    auto copy = doc;
    next.id = copy.allocateId("platform");
    next.points = {snapped};
    message = "Platform started at its top. Click to place points; double-click or Enter finishes; Esc "
              "cancels.";
    platformDraft = std::move(next);
    selected.clear();
    kind = Kind::None;
    platformPoint.reset();
    dirtyCanvas = true;
}

void LevelEditor::followPlatformGesture(WorldPoint& point, double reach, bool bypass) {
    const auto& doc = session.document();
    const bool snapping = roomSnap && !bypass;
    const bool steps = ImGui::GetIO().KeyShift;
    auto snapAt = [&](WorldPoint at, const prkos::organic::Id& skip, std::optional<WorldPoint> from) {
        if (steps && from) {
            return PlatformSnap{
                constrainDirection(*from, at, snapping ? roomGridM : 0), PlatformTarget::Step, {}};
        }
        if (!snapping) {
            return PlatformSnap{at, PlatformTarget::Free, {}};
        }
        return snapPlatformPoint(at, reach, roomGridM, doc.buildingPlatforms, doc.buildingTunnels,
                                 doc.buildingRooms, session.buildingGround(), skip);
    };
    auto show = [&](const PlatformSnap& snap) {
        if (!(snap.at == platformSnap.at) || snap.target != platformSnap.target ||
            snap.owner != platformSnap.owner) {
            platformSnap = snap;
            dirtyCanvas = true;
        }
    };
    if (platformGrab) {
        const auto* platform = selectedPlatform();
        // A press only changes the platform once the pointer moves: a click chooses.
        if (!platform || !dragging || !ImGui::IsMouseDragging(ImGuiMouseButton_Left, 1.f)) {
            return;
        }
        auto next = *platform;
        const auto k = platformGrab->index;
        if (platformGrab->kind == PlatformPart::Point) {
            std::optional<WorldPoint> from;
            if (k > 0) {
                from = platform->points[k - 1];
            } else if (k + 1 < platform->points.size()) {
                from = platform->points[k + 1];
            }
            auto snap = snapAt(point, platform->id, from);
            // Where it may go: a target too steep or behind a neighbour is kept as near as it can be.
            const auto kept = keepPlatformPoint(*platform, k, snap.at);
            if (!(kept == snap.at)) {
                snap = {kept, PlatformTarget::Free, {}};
            }
            show(snap);
            point = snap.at;
            next.points[k] = point;
        } else {
            WorldPoint delta{point.x - origin.x, point.y - origin.y};
            if (snapping) {
                delta = {roomGridM * std::round(delta.x / roomGridM),
                         roomGridM * std::round(delta.y / roomGridM)};
            }
            for (const auto end : {k, k + 1}) {
                next.points[end] = {platform->points[end].x + delta.x, platform->points[end].y + delta.y};
            }
        }
        // A segment dragged too steep would leave no platform: it waits where it was.
        if (next.valid()) {
            previewPlatform(std::move(next));
        }
        return;
    }
    // Drawing: the pointer snaps before the click, so that the target shows.
    std::optional<WorldPoint> from;
    if (platformDraft) {
        from = platformDraft->points.back();
    }
    auto snap = snapAt(point, {}, from);
    if (platformDraft) {
        const auto kept = keepPlatformPoint(*platformDraft, platformDraft->points.size(), snap.at);
        if (!(kept == snap.at)) {
            snap = {kept, PlatformTarget::Free, {}};
        }
    }
    show(snap);
    point = snap.at;
    if (platformDraft) {
        auto next = *platformDraft;
        if (apart(next.points.back(), point)) {
            next.points.push_back(point);
        }
        previewPlatform(next.points.size() >= 2 ? std::optional{std::move(next)} : std::nullopt);
    }
}

void LevelEditor::finishPlatformGesture() {
    const auto grab = platformGrab;
    const auto next = platformPreview;
    platformGrab.reset();
    platformSnap = {};
    previewPlatform(std::nullopt);
    const auto* platform = selectedPlatform();
    if (!grab || !next || !platform || *next == *platform) {
        return; // a click chooses
    }
    // One undo step: the supports are derived, cast again with it.
    session.setBuildingPlatform(*next);
    editName = "building platform";
    message = grab->kind == PlatformPart::Point ? "Point moved: the supports follow." : "Segment moved.";
}

void LevelEditor::finishPlatformDraft() {
    if (!platformDraft) {
        return;
    }
    if (!platformDraft->valid()) {
        message = "Place a second point first: a platform needs two points apart.";
        return;
    }
    const auto next = *platformDraft;
    platformDraft.reset();
    platformSnap = {};
    previewPlatform(std::nullopt);
    selected = session.addBuildingPlatform(next);
    kind = Kind::BuildingPlatform;
    platformPoint.reset();
    focusBuildings = true;
    inspector = true;
    editName = "building platform";
    message = "Platform drawn. Drag its points to change it; Delete removes it.";
}

void LevelEditor::retractPlatformPoint() {
    if (!platformDraft) {
        return;
    }
    platformDraft->points.pop_back();
    dirtyCanvas = true;
    if (platformDraft->points.empty()) {
        platformDraft.reset();
        previewPlatform(std::nullopt);
        message = "Platform cancelled.";
        return;
    }
    auto next = *platformDraft;
    const auto kept = keepPlatformPoint(next, next.points.size(), pointer);
    if (apart(next.points.back(), kept)) {
        next.points.push_back(kept);
    }
    previewPlatform(next.points.size() >= 2 ? std::optional{std::move(next)} : std::nullopt);
    message = "Point taken back.";
}

bool LevelEditor::pickBuildingPlatform(WorldPoint point, double tolerance, const prkos::organic::Id& previous,
                                       bool space) {
    const auto& platforms = session.document().buildingPlatforms;
    auto onTop = [&](const std::optional<PlatformPart>& part) {
        return part && (part->kind != PlatformPart::Segment ||
                        std::hypot(part->at.x - point.x, part->at.y - point.y) <= tolerance);
    };
    const Platform* hit = nullptr;
    std::optional<PlatformPart> part;
    if (!space) {
        const auto it = std::ranges::find(platforms, previous, &Platform::id);
        if (it != platforms.end()) {
            if (auto found = platformPartAt(*it, point, tolerance); onTop(found)) {
                hit = &*it;
                part = found;
            }
        }
    }
    // The last drawn lies on top.
    for (auto it = platforms.rbegin(); !hit && it != platforms.rend(); ++it) {
        auto found = platformPartAt(*it, point, tolerance);
        if (space ? found.has_value() : onTop(found)) {
            hit = &*it;
            part = found;
        }
    }
    if (!hit) {
        return false;
    }
    const bool again = hit->id == previous;
    selected = hit->id;
    kind = Kind::BuildingPlatform;
    platformPoint = part->kind == PlatformPart::Segment ? std::nullopt : std::optional{part->index};
    (tool == Tool::Building ? focusBuildings : focusSelection) = true;
    dirtyCanvas = true;
    if (again && part->kind == PlatformPart::Segment && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
        // On the top, at a step of the grid along it while snapping.
        const bool snapping = roomSnap && !ImGui::GetIO().KeyAlt;
        const auto a = hit->points[part->index], b = hit->points[part->index + 1];
        const auto at = pointOnSegment(point, a, b, snapping ? roomGridM : 0, tolerance);
        const auto inserted = withPlatformPoint(*hit, part->index, at);
        if (inserted.valid()) {
            session.setBuildingPlatform(inserted);
            platformPoint = part->index + 1;
            editName = "building platform";
            message = "Point inserted. Drag it to bend the platform.";
            return true;
        }
    }
    platformGrab = part;
    origin = pointer = point;
    dragging = true;
    message = part->kind == PlatformPart::Segment
                  ? "Platform selected. Drag the segment to move it; double-click its top to insert a point."
                  : "Point chosen. Drag it to change the top; Delete removes it.";
    return true;
}

void LevelEditor::deleteBuildingPlatform() {
    const auto* platform = selectedPlatform();
    if (!platform) {
        return;
    }
    editName = "building platform";
    if (platformPoint && *platformPoint < platform->points.size() && platform->points.size() > 2) {
        auto next = *platform;
        next.points.erase(next.points.begin() + std::ptrdiff_t(*platformPoint));
        if (next.valid()) {
            platformPoint.reset();
            session.setBuildingPlatform(next);
            message = "Point removed.";
            return;
        }
        message = "Removing the point would leave a segment steeper than the platform allows.";
        return;
    }
    const bool point = platformPoint.has_value();
    const auto id = platform->id; // the edit replaces the platform it refers to
    platformPoint.reset();
    session.erase(id);
    selected.clear();
    kind = Kind::None;
    message = point ? "Platform removed: a platform keeps at least two points." : "Platform removed.";
}

void LevelEditor::drawPlatformGuides(SDL_Renderer* renderer, const prkos::Camera& camera,
                                     const prkos::Viewport& view, float scale) {
    const double pixel = scale / camera.pixelsPerMeter(view); // metres in a pixel of the interface
    auto line = [&](WorldPoint a, WorldPoint b) {
        const auto p = camera.project(a, view), q = camera.project(b, view);
        checkSdl(SDL_RenderLine(renderer, float(p.x), float(p.y), float(q.x), float(q.y)), "Draw a platform");
    };
    auto square = [&](WorldPoint p, double r) {
        r *= pixel;
        line({p.x - r, p.y - r}, {p.x + r, p.y - r});
        line({p.x + r, p.y - r}, {p.x + r, p.y + r});
        line({p.x + r, p.y + r}, {p.x - r, p.y + r});
        line({p.x - r, p.y + r}, {p.x - r, p.y - r});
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
    // The top, and on the chosen one the slab's thickness under it.
    auto top = [&](const Platform& platform, bool chosen) {
        for (size_t s = 0; s + 1 < platform.points.size(); ++s) {
            const auto a = platform.points[s], b = platform.points[s + 1];
            line(a, b);
            if (chosen) {
                const auto up = freeSide(a, b);
                const double d = platform.thicknessM;
                line({a.x - up.x * d, a.y - up.y * d}, {b.x - up.x * d, b.y - up.y * d});
            }
        }
    };
    const auto& doc = session.document();
    const auto* chosen = selectedPlatform();
    const bool shown = overlays || tool == Tool::Building;
    for (const auto& platform : doc.buildingPlatforms) {
        const bool current = chosen && platform.id == chosen->id;
        if ((current && platformPreview) || !(shown || current)) {
            continue; // the one being edited is drawn where it would go, below
        }
        color(renderer, current ? referenceColour : lineColour);
        top(platform, current);
    }
    // Where a support found nothing to stand on: the slab stays, marked for the designer.
    if (shown) {
        const auto& cast = castingDraft() ? draftCast : session.buildings();
        color(renderer, unresolvedColour);
        for (const auto& building : cast) {
            for (const auto& missing : building.unsupported) {
                const auto p = missing.at;
                const double r = 6 * pixel;
                line({p.x - r, p.y - r}, {p.x + r, p.y + r});
                line({p.x - r, p.y + r}, {p.x + r, p.y - r});
                note(p, "no support", unresolvedColour);
            }
        }
    }
    const Platform* edited = platformPreview ? &*platformPreview : platformDraft ? &*platformDraft : chosen;
    if (edited) {
        color(renderer, referenceColour);
        top(*edited, true);
        const auto& points = edited->points;
        const size_t placed = platformDraft ? platformDraft->points.size() : points.size();
        color(renderer, handleColour);
        for (size_t k = 0; k < std::min(placed, points.size()); ++k) {
            square(points[k], platformPoint == k ? 5 : 3.5);
        }
    }
    // The target the pointer snaps to, before the click.
    const bool drawing = tool == Tool::Building && buildingMode == BuildingMode::Platform;
    const bool movingPoint = platformGrab && platformGrab->kind == PlatformPart::Point && platformPreview;
    if ((drawing || movingPoint) && platformSnap.target > PlatformTarget::Grid) {
        color(renderer, snapColour);
        circle(platformSnap.at, 7);
        note(platformSnap.at, targetName(platformSnap.target), snapColour);
    }
    // The active segment: drawn to the pointer, or ending at the point being moved.
    std::optional<std::pair<WorldPoint, WorldPoint>> active;
    if (platformDraft && platformPreview && platformPreview->points.size() > platformDraft->points.size()) {
        const auto& p = platformPreview->points;
        active = std::pair{p[p.size() - 2], p.back()};
    } else if (movingPoint) {
        const auto& p = platformPreview->points;
        const auto k = platformGrab->index;
        if (k > 0) {
            active = std::pair{p[k - 1], p[k]};
        } else if (p.size() > 1) {
            active = std::pair{p[1], p[0]};
        }
    }
    if (active) {
        const auto [a, b] = *active;
        char text[96];
        std::snprintf(text, sizeof text, "%.2f m   %.1f deg", std::hypot(b.x - a.x, b.y - a.y),
                      slopeDeg(a, b));
        auto at = b;
        at.y += 18 * pixel;
        note(at, text, referenceColour);
    }
}

void LevelEditor::inspectBuildingPlatform(prkos::Camera& camera) {
    const auto* platform = selectedPlatform();
    if (!platform) {
        return;
    }
    const auto& doc = session.document();
    section("BUILDING PLATFORM");
    value("ID", prkos::idText(platform->id));
    ImGui::Text("Length   %.2f m     Points   %zu", lengthOf(*platform), platform->points.size());
    // What the generator made of it: its supports, and where one found nothing to stand on.
    size_t supports = 0, missing = 0;
    for (const auto& building : session.buildings()) {
        supports +=
            size_t(std::ranges::count(building.supports, platform->id, &prkos::buildings::Support::platform));
        missing += size_t(
            std::ranges::count(building.unsupported, platform->id, &prkos::buildings::Unsupported::platform));
    }
    if (missing) {
        ImGui::TextColored({1.f, .45f, .35f, 1.f}, "%zu supports, %zu places with nothing to stand on",
                           supports, missing);
    } else {
        ImGui::Text("%zu supports", supports);
    }
    auto next = *platform;
    auto slider = [&](const char* label, double& field, float low, float high, const char* hint) {
        float shown = float(field);
        if (ImGui::SliderFloat(label, &shown, low, high, "%.2f")) {
            field = shown;
        }
        traceItem(label);
        tip(hint);
    };
    slider("Thickness (m)", next.thicknessM, .1f, 2.f,
           "How thick the slab is, square to its top; the same however far it spans.");
    slider("End rounding (m)", next.endRoundingM, 0.f, 1.f,
           "How round the lower corner of a free end is. The top keeps its full length.");
    slider("Joint radius (m)", next.jointRadiusM, 0.f, 5.f,
           "How far the underside blends into the wall, the tunnel or the platform it joins.");
    if (ImGui::RadioButton("Auto supports", next.supports == SupportMode::Auto)) {
        next.supports = SupportMode::Auto;
    }
    traceItem("Auto supports");
    tip("Place supports where the slab needs them: on the ground and where it joins nothing, none; between "
        "two bearings a bridge; from one a cantilever; else a column from the ground below.");
    ImGui::SameLine();
    if (ImGui::RadioButton("Indoors too", next.supports == SupportMode::Indoors)) {
        next.supports = SupportMode::Indoors;
    }
    traceItem("Indoors too");
    tip("As Auto, and in the rooms as well: a column stands on a room's floor under the slab. Windows in the "
        "wall behind it keep clear of where it meets the wall.");
    ImGui::SameLine();
    if (ImGui::RadioButton("No supports", next.supports == SupportMode::None)) {
        next.supports = SupportMode::None;
    }
    traceItem("No supports");
    tip("No supports: the slab stays as drawn, its joints kept.");
    ImGui::Checkbox("Terrain masking##platform", &next.terrainMasking);
    traceItem("Terrain masking##platform");
    tip("Set the slab into the terrain where it lies in it: it takes the rock it overlaps, and digs nothing "
        "over its top. Off: the rock stays whole over it.");
    ImGui::Checkbox("Inherit building settings##platform", &next.inherit);
    traceItem("Inherit building settings##platform");
    tip("Take the depth from what the platform joins and the supports' rib width from the casting style.");
    if (platform->inherit && !next.inherit) {
        // From the values it had: the platform does not change until a slider moves.
        next.depthM = doc.buildingStyle.depthM;
        next.ribM = doc.buildingStyle.ribM;
    }
    ImGui::BeginDisabled(next.inherit);
    slider("Depth (m)##platform", next.depthM, .5f, 20.f, "How far back from the front the slab reaches.");
    slider("Rib width (m)", next.ribM, .1f, 2.f,
           "How wide the end ribs of its supports are; the others scale with it.");
    ImGui::EndDisabled();

    const bool point = platformPoint && *platformPoint < next.points.size();
    if (point) {
        auto& p = next.points[*platformPoint];
        char title[48];
        std::snprintf(title, sizeof title, "POINT %zu", *platformPoint + 1);
        section(title);
        toolkit::inputNumber("X (m)##platform", p.x);
        traceItem("X (m)##platform");
        tip("Enter applies it.");
        toolkit::inputNumber("Y (m)##platform", p.y);
        traceItem("Y (m)##platform");
        tip("Enter applies it. Y grows downwards: the top of the slab, where characters walk.");
    }
    if (next != *platform) {
        try {
            editStart = SDL_GetTicksNS();
            session.setBuildingPlatform(next, amending);
            editName = "building platform";
            message = "Platform updated.";
            dirtyCanvas = true;
        } catch (const std::exception& error) {
            message = error.what();
        }
        amending = ImGui::IsAnyItemActive();
    } else {
        amending = amending && ImGui::IsAnyItemActive();
    }
    if (button("Focus platform", "Fit this platform in the canvas.")) {
        fit(camera, canvasView, true);
    }
    ImGui::SameLine();
    if (button(point ? "Delete point" : "Delete platform",
               point ? "Remove this point of the platform. Delete" : "Remove this platform. Delete")) {
        action(SDLK_DELETE, camera);
    }
}
} // namespace foundry
