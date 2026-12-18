// Camera controls and the minimap of the level editor, following the terrain prototype's editor:
//
//   drag empty space, right / middle button or Space + drag   pan
//   wheel                                                    zoom around the pointer
//   horizontal scroll                                        pan sideways
//   + / -, the toolbar's - + 1:1 Fit                         zoom around the centre, actual size, fit
//   arrows                                                   pan
//   F or Home                                                fit the level
//   minimap                                                  click or drag to move the view there
#include "levelEditor.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace foundry {
namespace {
using prkos::WorldPoint;
constexpr double panThreshold = 4;  // drawable pixels a press may move and still be a click
constexpr double maximumZoom = 8;   // 2 m across the canvas
constexpr double scrollPixels = 40; // one notch of horizontal scroll

/// Colours of the prototype's minimap.
constexpr SDL_Color minimapBackground{30, 30, 30, 255}, minimapAir{58, 58, 58, 255},
    minimapGround{44, 44, 44, 255}, minimapRock{201, 122, 51, 255}, minimapStructure{140, 168, 170, 255};
} // namespace

std::optional<prkos::organic::Bounds> LevelEditor::extent(bool selectedOnly) const {
    double left = std::numeric_limits<double>::infinity(), right = -left, top = left, bottom = right;
    auto include = [&](WorldPoint p) {
        left = std::min(left, p.x);
        right = std::max(right, p.x);
        top = std::min(top, p.y);
        bottom = std::max(bottom, p.y);
    };
    auto wanted = [&](const prkos::organic::Id& id) {
        return !selectedOnly || id == selected || group.contains(id);
    };
    const auto& doc = session.document();
    for (const auto& path : doc.authored.paths) {
        if (wanted(path.id)) {
            std::ranges::for_each(path.points, include);
        }
    }
    for (const auto& a : doc.authored.anchors) {
        if (wanted(a.id)) {
            include(a.position);
        }
    }
    for (const auto& a : doc.moduleMounts()) {
        if (wanted(a.id)) {
            include(a.position);
        }
    }
    for (const auto& b : doc.beds) {
        if (wanted(b.id)) {
            include({b.left, b.top});
            include({b.right, b.top});
        }
    }
    auto includeBounds = [&](const prkos::organic::Bounds& b) {
        include({b.left, b.top});
        include({b.right, b.bottom});
    };
    for (const auto& r : doc.authored.reservations) {
        if (wanted(r.id)) {
            includeBounds(r.bounds);
        }
    }
    for (const auto& r : doc.regions) {
        if (wanted(r.id)) {
            includeBounds(r.bounds);
        }
    }
    for (const auto& r : doc.buildingRooms) {
        if (wanted(r.id)) {
            includeBounds(r.bounds);
        }
    }
    for (const auto& t : doc.buildingTunnels) {
        if (wanted(t.id)) {
            for (const auto& p : t.points) {
                include(p.at);
            }
        }
    }
    for (const auto& p : doc.buildingPlatforms) {
        if (wanted(p.id)) {
            for (const auto& at : p.points) {
                include(at);
            }
        }
    }
    if (!selectedOnly) {
        // The cast buildings, with their backs drawn higher in the level's view.
        const double rise = doc.perspective.rise * doc.buildingStyle.depthM;
        for (const auto& building : session.buildings()) {
            includeBounds(building.bounds);
            include({building.bounds.left, building.bounds.top - rise});
        }
    }
    auto includeSurvey = [&](const auto& owners) {
        for (const auto& owner : owners) {
            if (wanted(owner.id)) {
                includeBounds(owner.bounds);
            }
        }
    };
    includeSurvey(doc.surveyedSolids());
    includeSurvey(doc.surveyMarks());
    if (doc.terrain) {
        if (!selectedOnly) {
            includeBounds(prkos::terrainExtent(*doc.terrain, doc.contentBounds()));
        }
        for (const auto& curve : doc.terrain->curves) {
            if (selectedOnly && curve.id == activeCurve) {
                std::ranges::for_each(curve.points, include);
            }
        }
    }
    if (!std::isfinite(left)) {
        return std::nullopt;
    }
    return prkos::organic::Bounds{left, right, top, bottom};
}

void LevelEditor::fit(prkos::Camera& camera, const prkos::Viewport& view, bool selectedOnly) const {
    camera = {{0, 0}, .25};
    if (const auto box = extent(selectedOnly)) {
        camera = {{(box->left + box->right) / 2, (box->top + box->bottom) / 2}, 1};
        camera.zoom = std::min(view.pixelWidth * .92 / std::max(2., box->right - box->left),
                               view.pixelHeight * .85 / std::max(2., box->bottom - box->top)) /
                      camera.pixelsPerMeter(view);
    }
}

double LevelEditor::minimumZoom(const prkos::Viewport& view) const {
    // Half the fitted size, as in the prototype, but never less able to zoom out than a game camera.
    prkos::Camera fitted;
    fit(fitted, view);
    return std::min(.25, fitted.zoom * .5);
}

void LevelEditor::clampCamera(prkos::Camera& camera, const prkos::Viewport& view) const {
    camera.zoom = std::clamp(camera.zoom, minimumZoom(view), maximumZoom);
    if (const auto box = extent()) {
        // The level may move towards the edge of the canvas but never leave it entirely, so a
        // designer cannot lose it; space just beyond its edge stays reachable for new elements.
        const double ppm = camera.pixelsPerMeter(view);
        const double halfWidth = .45 * view.pixelWidth / ppm, halfHeight = .45 * view.pixelHeight / ppm;
        camera.center.x = std::clamp(camera.center.x, box->left - halfWidth, box->right + halfWidth);
        camera.center.y = std::clamp(camera.center.y, box->top - halfHeight, box->bottom + halfHeight);
    }
}

void LevelEditor::zoomCentre(prkos::Camera& camera, double steps) const {
    camera.zoomAt({canvasView.pixelWidth * .5, canvasView.pixelHeight * .5}, steps, canvasView,
                  minimumZoom(canvasView), maximumZoom);
}

void LevelEditor::actualSize(prkos::Camera& camera) const {
    camera.zoom = 1;
    camera.zoom = prkos::terrainUnitsPerMetre / camera.pixelsPerMeter(canvasView);
}

void LevelEditor::panFromClick(WorldPoint point) {
    pan = PanGesture{ImGuiMouseButton_Left, 0, point};
}

bool LevelEditor::navigate(prkos::Camera& camera, prkos::PixelPoint cursor, bool hovered) {
    const auto& io = ImGui::GetIO();
    panClick.reset();
    bool consumed = false;
    if (hovered && io.MouseWheelH != 0) {
        camera.pan(canvasView.toPixels(io.MouseWheelH * scrollPixels, 0), canvasView);
        consumed = true;
    }
    if (hovered && io.MouseWheel != 0) {
        camera.zoomAt(cursor, io.MouseWheel, canvasView, minimumZoom(canvasView), maximumZoom);
        consumed = true;
    }
    if (!pan && hovered && !dragging && !curveDrag && !trail) {
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Middle)) {
            pan = PanGesture{ImGuiMouseButton_Middle, 0, std::nullopt};
        } else if (ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
            pan = PanGesture{ImGuiMouseButton_Right, 0, camera.unproject(cursor, canvasView)};
        } else if (ImGui::IsKeyDown(ImGuiKey_Space) && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
            pan = PanGesture{ImGuiMouseButton_Left, 0, std::nullopt};
        }
    }
    if (!pan) {
        return consumed;
    }
    if (!ImGui::IsMouseDown(pan->button)) {
        if (pan->moved < panThreshold && pan->click) {
            panClick = pan;
        }
        pan.reset();
        dirtyCanvas = true;
        return true;
    }
    const auto delta = canvasView.toPixels(io.MouseDelta.x, io.MouseDelta.y);
    pan->moved += std::abs(delta.x) + std::abs(delta.y);
    if (pan->moved >= panThreshold) {
        camera.pan(delta, canvasView);
    }
    return true;
}

bool LevelEditor::minimap(Graphics& graphics, prkos::Camera& camera, float left, float top, float width,
                          float height) {
    const auto box = extent();
    if (!showMinimap || !box || width < 200 || height < 140) {
        minimapDrag = false;
        return false;
    }
    const float u = ui.scale();
    const double worldWidth = std::max(1., box->right - box->left);
    const double worldHeight = std::max(1., box->bottom - box->top);
    // At most 220 x 110 points and a third of the canvas, in the level's proportions.
    const double fit =
        std::min(std::min(220. * u, width / 3.) / worldWidth, std::min(110. * u, height / 3.) / worldHeight);
    const float w = float(worldWidth * fit), h = float(worldHeight * fit);
    const ImVec2 min{left + width - w - 10 * u, top + height - h - 10 * u}, max{min.x + w, min.y + h};
    const double density = double(canvasView.pixelWidth) / width;
    const int pixelWidth = std::max(1, int(std::lround(w * density)));
    const int pixelHeight = std::max(1, int(std::lround(h * density)));
    const prkos::Viewport mapView{pixelWidth, pixelHeight, pixelWidth, pixelHeight};
    prkos::Camera mapCamera{{(box->left + box->right) / 2, (box->top + box->bottom) / 2}, 1};
    mapCamera.zoom = fit * density / mapCamera.pixelsPerMeter(mapView);

    // The picture changes with the document and the terrain only; redraw it then.
    float textureWidth = 0, textureHeight = 0;
    if (minimapTexture) {
        SDL_GetTextureSize(minimapTexture.get(), &textureWidth, &textureHeight);
    }
    const auto* terrain = session.terrain().get();
    if (!minimapTexture || int(textureWidth) != pixelWidth || int(textureHeight) != pixelHeight ||
        minimapRevision != session.currentRevision() || minimapTerrain != terrain || minimapBounds != *box) {
        auto* renderer = graphics.drawTarget();
        if (!minimapTexture || int(textureWidth) != pixelWidth || int(textureHeight) != pixelHeight) {
            minimapTexture.reset(SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET,
                                                   pixelWidth, pixelHeight));
            checkSdl(bool(minimapTexture), "Allocate the minimap");
        }
        checkSdl(SDL_SetRenderTarget(renderer, minimapTexture.get()), "Select the minimap");
        color(renderer, minimapBackground);
        checkSdl(SDL_RenderClear(renderer), "Clear the minimap");
        auto fillBox = [&](WorldPoint a, WorldPoint b) {
            const auto p = mapCamera.project(a, mapView), q = mapCamera.project(b, mapView);
            const SDL_FRect rect{float(p.x), float(p.y), float(q.x - p.x), float(q.y - p.y)};
            checkSdl(SDL_RenderFillRect(renderer, &rect), "Fill the minimap");
        };
        if (terrain) {
            const auto& reach = terrain->extent;
            color(renderer, minimapAir);
            fillBox({reach.left, reach.top}, {reach.right, reach.bottom});
            color(renderer, minimapGround);
            fillBox({reach.left, terrain->brief.groundY}, {reach.right, reach.bottom});
            color(renderer, minimapRock);
            fillSilhouette(renderer, collisionOutline(*terrain), mapCamera, mapView);
        }
        color(renderer, minimapStructure);
        for (const auto& [id, assembly] : session.islands().assemblies()) {
            fillSilhouette(renderer, assembly.world->contours, mapCamera, mapView);
        }
        for (const auto& region : session.document().regions) {
            const auto& b = region.bounds;
            fillBox({b.left, b.top}, {b.right, b.bottom});
        }
        for (const auto& building : session.buildings()) {
            fillSilhouette(renderer, building.outline, mapCamera, mapView);
        }
        checkSdl(SDL_SetRenderTarget(renderer, nullptr), "Restore the editor backbuffer");
        minimapRevision = session.currentRevision();
        minimapTerrain = terrain;
        minimapBounds = *box;
    }

    auto* list = ImGui::GetWindowDrawList();
    auto toMap = [&](WorldPoint p) {
        return ImVec2{min.x + float((p.x - box->left) * fit), min.y + float((p.y - box->top) * fit)};
    };
    list->AddImage(reinterpret_cast<ImTextureID>(minimapTexture.get()), min, max);
    list->PushClipRect(min, max, true);
    if (const auto* brief = visibleTerrain()) {
        constexpr ImU32 colours[] = {IM_COL32(120, 220, 255, 255), IM_COL32(255, 196, 94, 255),
                                     IM_COL32(156, 240, 138, 255), IM_COL32(255, 143, 184, 255),
                                     IM_COL32(201, 166, 255, 255), IM_COL32(127, 240, 224, 255),
                                     IM_COL32(255, 160, 122, 255)};
        for (size_t c = 0; c < brief->curves.size(); ++c) {
            std::vector<ImVec2> points;
            for (const WorldPoint p : sampleCurve(brief->curves[c].points, 1 / fit, brief->groundY)) {
                points.push_back(toMap(p));
            }
            list->AddPolyline(points.data(), int(points.size()), colours[c % std::size(colours)], 0,
                              1.2f * u);
        }
    }
    const WorldPoint viewMin = camera.unproject({0, 0}, canvasView);
    const WorldPoint viewMax =
        camera.unproject({double(canvasView.pixelWidth), double(canvasView.pixelHeight)}, canvasView);
    list->AddRect(toMap(viewMin), toMap(viewMax), IM_COL32(255, 255, 255, 255), 0, 0, 1.5f * u);
    list->PopClipRect();
    list->AddRect({min.x - 1, min.y - 1}, {max.x + 1, max.y + 1}, IM_COL32(90, 104, 104, 255));

    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const bool over = mouse.x >= min.x && mouse.x < max.x && mouse.y >= min.y && mouse.y < max.y &&
                      ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
    if (over && !pan && !dragging && !curveDrag && !trail && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        minimapDrag = true;
    }
    if (minimapDrag && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        minimapDrag = false;
    }
    if (minimapDrag) {
        camera.center = {box->left + std::clamp(double(mouse.x - min.x), 0., double(w)) / fit,
                         box->top + std::clamp(double(mouse.y - min.y), 0., double(h)) / fit};
    }
    if (over && !minimapDrag) {
        ImGui::SetTooltip("Click or drag to move the view");
    }
    return over || minimapDrag;
}
} // namespace foundry
