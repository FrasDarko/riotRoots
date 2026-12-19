// The Terrain tool (T): draw and edit the walk curves the level's rock is generated from.
//
// It works like the terrain prototype's editor:
//   drag a point                         move it; a quick preview of the rock follows the pointer and
//                                        the final rock is generated when the button is released
//   Shift + drag, or drag in Draw mode   draw a new level of the terrain (left to right)
//   click a line                         select it
//   double-click empty space             add a point to the selected line
//   double-click or right-click a point  delete it (a line left with one point disappears)
//   Delete                               delete the selected line
//   green circle                         a line end that joins another line: a ramp between levels
// The camera controls are shared with every tool (navigation.cpp).
#include "levelEditor.hpp"
#include "prkos/platform/graphicsDevice.hpp"
#include "toolkit/numericInput.hpp"
#include "ui/workspaceControls.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <optional>
#include <random>

namespace foundry {
namespace {
using prkos::PixelPoint;
using prkos::WorldPoint;
using prkos::organic::Ring;

constexpr double pointReach = 12; // drawable pixels (before display scaling), as in the prototype
constexpr double curveReach = 10;
constexpr double trailStep = 3; // a drawn trail records a point every 3 pixels

constexpr SDL_Color curveColours[] = {{120, 220, 255, 255}, {255, 196, 94, 255},  {156, 240, 138, 255},
                                      {255, 143, 184, 255}, {201, 166, 255, 255}, {127, 240, 224, 255},
                                      {255, 160, 122, 255}};
constexpr SDL_Color previewRock{150, 112, 84, 255}, outline{238, 196, 150, 255}, walkShadow{8, 40, 16, 150},
    walkLine{110, 255, 140, 242}, groundLine{255, 255, 255, 90}, joinedEnd{140, 255, 160, 242},
    pointFill{20, 30, 40, 217}, hoverFill{255, 255, 255, 255}, dragFill{255, 210, 122, 255},
    trailColour{255, 255, 255, 255};

SDL_FColor floatColour(SDL_Color c) {
    return {c.r / 255.f, c.g / 255.f, c.b / 255.f, c.a / 255.f};
}

/// A line of the given width through drawable pixels, as one quad per segment.
void polyline(SDL_Renderer* renderer, const std::vector<PixelPoint>& points, float width, SDL_Color c,
              bool closed = false) {
    if (points.size() < 2) {
        return;
    }
    const auto colour = floatColour(c);
    std::vector<SDL_Vertex> vertices;
    std::vector<int> indices;
    const size_t segments = closed ? points.size() : points.size() - 1;
    vertices.reserve(segments * 4);
    indices.reserve(segments * 6);
    for (size_t i = 0; i < segments; ++i) {
        const PixelPoint a = points[i], b = points[(i + 1) % points.size()];
        const double dx = b.x - a.x, dy = b.y - a.y, length = std::hypot(dx, dy);
        if (length == 0) {
            continue;
        }
        const float nx = float(-dy / length * width / 2), ny = float(dx / length * width / 2);
        const int base = int(vertices.size());
        for (const auto& [x, y] : {std::pair{a.x + nx, a.y + ny}, std::pair{a.x - nx, a.y - ny},
                                   std::pair{b.x - nx, b.y - ny}, std::pair{b.x + nx, b.y + ny}}) {
            vertices.push_back({{float(x), float(y)}, colour, {0, 0}});
        }
        for (const int k : {0, 1, 2, 0, 2, 3}) {
            indices.push_back(base + k);
        }
    }
    checkSdl(SDL_RenderGeometry(renderer, nullptr, vertices.data(), int(vertices.size()), indices.data(),
                                int(indices.size())),
             "Draw a terrain guide");
}

std::vector<PixelPoint> circlePoints(PixelPoint centre, double radius) {
    std::vector<PixelPoint> points;
    constexpr int sides = 16;
    for (int i = 0; i < sides; ++i) {
        const double a = 2 * std::numbers::pi * i / sides;
        points.push_back({centre.x + radius * std::cos(a), centre.y + radius * std::sin(a)});
    }
    return points;
}

void disc(SDL_Renderer* renderer, PixelPoint centre, double radius, SDL_Color fill) {
    const auto rim = circlePoints(centre, radius);
    const auto colour = floatColour(fill);
    std::vector<SDL_Vertex> vertices{{{float(centre.x), float(centre.y)}, colour, {0, 0}}};
    std::vector<int> indices;
    for (size_t i = 0; i < rim.size(); ++i) {
        vertices.push_back({{float(rim[i].x), float(rim[i].y)}, colour, {0, 0}});
        indices.insert(indices.end(), {0, int(i) + 1, int((i + 1) % rim.size()) + 1});
    }
    checkSdl(SDL_RenderGeometry(renderer, nullptr, vertices.data(), int(vertices.size()), indices.data(),
                                int(indices.size())),
             "Draw a terrain point");
}

void dashed(SDL_Renderer* renderer, PixelPoint a, PixelPoint b, double dash, double gap, float width,
            SDL_Color c) {
    const double length = std::hypot(b.x - a.x, b.y - a.y);
    for (double t = 0; t < length; t += dash + gap) {
        const double e = std::min(length, t + dash);
        polyline(renderer,
                 {{a.x + (b.x - a.x) * t / length, a.y + (b.y - a.y) * t / length},
                  {a.x + (b.x - a.x) * e / length, a.y + (b.y - a.y) * e / length}},
                 width, c);
    }
}

/// The terrain a new level gets: flat ground under whatever the level holds already.
prkos::TerrainBrief defaultTerrain(const std::optional<prkos::organic::Bounds>& content) {
    prkos::TerrainBrief brief;
    if (content) {
        brief.groundY = std::ceil(content->bottom);
    }
    return brief;
}
} // namespace

const prkos::TerrainBrief* LevelEditor::visibleTerrain() const {
    if (terrainDraft) {
        return &*terrainDraft;
    }
    const auto& terrain = session.document().terrain;
    return terrain ? &*terrain : nullptr;
}

std::optional<size_t> LevelEditor::activeIndex(const prkos::TerrainBrief& brief) const {
    const auto it = std::ranges::find(brief.curves, activeCurve, &prkos::Path::id);
    return it == brief.curves.end() ? std::nullopt : std::optional(size_t(it - brief.curves.begin()));
}

prkos::TerrainBrief& LevelEditor::draftTerrain() {
    if (!terrainDraft) {
        terrainDraft = session.document().terrain.value_or(defaultTerrain(extent()));
    }
    return *terrainDraft;
}

void LevelEditor::commitTerrain(const char* what) {
    if (!terrainDraft) {
        return;
    }
    dirtyCanvas = true;
    if (session.document().terrain == terrainDraft) {
        dropTerrainDraft(); // nothing changed
        return;
    }
    editStart = SDL_GetTicksNS();
    pendingTerrain = what;
    pendingRevision = session.currentRevision();
    terrainPreview.request(*terrainDraft, prkos::TerrainDetail::Full, session.terrain(), visibleView(),
                           session.document().contentBounds());
}

void LevelEditor::applyTerrain() {
    auto brief = std::move(*terrainDraft);
    const char* what = pendingTerrain;
    dropTerrainDraft();
    try {
        session.setTerrain(std::move(brief)); // immediate when the worker's terrain was offered
    } catch (const std::exception& error) {
        message = error.what(); // nothing changed
        return;
    }
    editName = what;
    const auto& terrain = *session.terrain();
    char text[128];
    std::snprintf(text, sizeof text,
                  "Terrain generated in %.0f ms (%zu of %zu pieces): %zu rock outlines, %zu walkable lines.",
                  terrain.piecesMs + terrain.joinMs + terrain.surveyMs, terrain.piecesBuilt,
                  terrain.pieces.size(), terrain.ground.solids.size(), terrain.ground.walks.size());
    message = text;
}

void LevelEditor::dropTerrainDraft() {
    terrainDraft.reset();
    previewTerrain.reset();
    terrainPreview.cancel();
    pendingTerrain = nullptr;
    dirtyCanvas = true;
}

prkos::Perspective LevelEditor::visibleView() const {
    return viewDraft.value_or(session.document().perspective);
}

void LevelEditor::commitView() {
    if (!viewDraft) {
        return;
    }
    dirtyCanvas = true;
    if (*viewDraft == session.document().perspective) {
        viewDraft.reset();
        return;
    }
    editStart = SDL_GetTicksNS();
    const auto& terrain = session.document().terrain;
    if (!terrain || terrainDraft) {
        applyView(); // nothing to generate first, or a terrain edit is under way: generate here
        return;
    }
    pendingView = true;
    pendingRevision = session.currentRevision();
    terrainPreview.request(*terrain, prkos::TerrainDetail::Full, session.terrain(), *viewDraft,
                           session.document().contentBounds());
}

void LevelEditor::applyView() {
    const auto view = *viewDraft;
    viewDraft.reset();
    pendingView = false;
    try {
        session.setPerspective(view); // immediate when the worker's terrain was offered
    } catch (const std::exception& error) {
        message = error.what();
        return;
    }
    editName = "view";
    char text[96];
    std::snprintf(text, sizeof text, "View set: seen from %.1f degrees, sun at %.0f degrees.", view.viewDeg(),
                  view.sunDeg);
    message = text;
    dirtyCanvas = true;
}

void LevelEditor::settleTerrain() {
    if (pendingView) {
        if (auto fresh = terrainPreview.take(); fresh && fresh->view == *viewDraft) {
            session.offerTerrain(std::move(fresh));
        }
        applyView();
    }
    if (!pendingTerrain) {
        return;
    }
    if (auto fresh = terrainPreview.take(); fresh && fresh->brief == *terrainDraft) {
        session.offerTerrain(std::move(fresh));
    }
    applyTerrain();
}

bool LevelEditor::materialShown(Graphics& graphics) const {
    return graphics.materialRenderer() && session.document().versions.assets == "slikarski-c-1";
}

void LevelEditor::updateTerrain(Graphics& graphics) {
    const auto& terrain = session.terrain();
    if (!materialShown(graphics)) {
        // The rock is painted for the material renderer only; without it the canvas fills its silhouette.
        terrainLayer.reset();
        earthLayer.reset();
        shownTerrain = nullptr;
        shownLayer = nullptr;
        earthworks.reset();
        earthRevision.reset();
    } else if (!terrainLayer) {
        terrainLayer =
            std::make_unique<prkos::paint::TerrainLayer>(graphics.gpuDevice(), prkos::platform::assetRoot());
        earthLayer = std::make_unique<prkos::paint::TerrainLayer>(graphics.gpuDevice(),
                                                                  prkos::platform::assetRoot(), 2);
    }
    updateContacts();
    // A terrain with buildings replaces the one shown together with what they leave on it.
    const bool waits = shownTerrain && terrain && contactRevision && !(traces && traces->terrain == terrain);
    const auto layer =
        traces && traces->terrain == terrain && traces->contact ? traces->contact->layer : nullptr;
    const auto same = [](const auto& a, const auto& b) { return a == b || (a && b && *a == *b); };
    if (terrainLayer && !waits && (terrain.get() != shownTerrain || !same(layer, shownLayer))) {
        shownTerrain = terrain.get();
        shownLayer = layer;
        std::shared_ptr<const prkos::terrain::scene::Scene> picture;
        prkos::paint::TerrainPlacement placement;
        if (terrain) {
            picture = {terrain, &terrain->scene}; // shares the terrain's lifetime
            placement.origin = {terrain->extent.left, terrain->extent.top};
            placement.unitsPerMetre = prkos::terrainUnitsPerMetre;
            placement.frontZ = terrain->frontZ;
        }
        terrainLayer->show(std::move(picture), placement, layer);
        dirtyCanvas = true;
    }
    if (earthLayer && (earthRevision != session.currentRevision() || earthTerrain != terrain.get())) {
        // The rooms or the rock changed: lay the rock over the rooms again. Painting starts over only
        // when the plates are not the same as before (an edit far from any room keeps them).
        earthRevision = session.currentRevision();
        earthTerrain = terrain.get();
        std::shared_ptr<const prkos::Earthworks> works;
        if (terrain && terrain->detail == prkos::TerrainDetail::Full) {
            works = prkos::buildEarthworks(*terrain, session.islands());
        }
        const auto plates = [](const auto& w) {
            return w ? prkos::terrain::toJson(w->description) : std::string();
        };
        if (!earthworks || !works || plates(earthworks) != plates(works)) {
            prkos::paint::TerrainPlacement placement;
            if (terrain) {
                placement.origin = {terrain->extent.left, terrain->extent.top};
                placement.unitsPerMetre = prkos::terrainUnitsPerMetre;
                placement.frontZ = terrain->frontZ;
            }
            earthworks = std::move(works);
            earthLayer->show(earthworks ? std::shared_ptr<const prkos::terrain::scene::Scene>(
                                              earthworks, &earthworks->scene)
                                        : nullptr,
                             placement);
            dirtyCanvas = true;
        }
    }
    if (pendingTerrain && session.currentRevision() != pendingRevision) {
        // Another edit reached the document first; the draft was made on an older one.
        dropTerrainDraft();
        message = "The terrain change was dropped because another edit came first. Please repeat it.";
    }
    if (pendingView && session.currentRevision() != pendingRevision) {
        viewDraft.reset();
        pendingView = false;
        terrainPreview.cancel();
        message = "The view change was dropped because another edit came first. Please repeat it.";
    }
    if (auto fresh = terrainPreview.take(); fresh && pendingView) {
        if (fresh->detail == prkos::TerrainDetail::Full && fresh->view == *viewDraft) {
            session.offerTerrain(std::move(fresh));
            applyView();
        }
    } else if (fresh && terrainDraft) {
        if (pendingTerrain && fresh->detail == prkos::TerrainDetail::Full && fresh->brief == *terrainDraft) {
            session.offerTerrain(std::move(fresh));
            applyTerrain();
        } else {
            previewTerrain = std::move(fresh);
        }
        dirtyCanvas = true;
    }
    if (pendingTerrain && !terrainPreview.busy() && !terrainPreview.error().empty()) {
        message = terrainPreview.error();
        dropTerrainDraft();
    }
    if (pendingView && !terrainPreview.busy() && !terrainPreview.error().empty()) {
        message = terrainPreview.error();
        viewDraft.reset();
        pendingView = false;
    }
    if (terrainLayer && (!terrainLayer->complete() || !earthLayer->complete())) {
        dirtyCanvas = true; // tiles are still arriving from the painting threads
    }
}

bool LevelEditor::busy() const {
    return renderStats.pending || (terrainLayer && !terrainLayer->complete()) ||
           (earthLayer && !earthLayer->complete()) || terrainPreview.busy() ||
           (contactRevision && contacts.busy());
}

void LevelEditor::terrainInput(prkos::Camera& camera, WorldPoint point, float scale, bool hovered) {
    const auto& io = ImGui::GetIO();
    const double metresPerPixel = 1 / camera.pixelsPerMeter(canvasView);
    const double reach = pointReach * scale * metresPerPixel;
    const prkos::TerrainBrief* brief = visibleTerrain();
    const auto hit =
        brief && hovered ? hitCurvePoint(*brief, point, reach, activeIndex(*brief)) : std::nullopt;

    if (!curveDrag && !trail && !pan && curveHover != hit) {
        curveHover = hit;
        dirtyCanvas = true;
    }
    if (hovered && (hit || curveDrag)) {
        ImGui::SetMouseCursor(curveDrag ? ImGuiMouseCursor_ResizeAll : ImGuiMouseCursor_Hand);
    }

    // A press that did not become a pan is a click: left selects a line, right deletes a point.
    if (panClick && brief) {
        const WorldPoint at = *panClick->click;
        if (panClick->button == ImGuiMouseButton_Right) {
            if (const auto target = hitCurvePoint(*brief, at, reach, activeIndex(*brief))) {
                removeCurvePoint(draftTerrain(), *target);
                commitTerrain("terrain point");
                curveHover.reset();
            }
        } else if (const auto line = hitCurve(*brief, at, curveReach * scale * metresPerPixel)) {
            activeCurve = brief->curves[*line].id;
            message = "Line selected. Double-click empty space to add a point to it; Delete removes it.";
        } // a click on empty space keeps the selection: it is the first half of a double-click
        dirtyCanvas = true;
    }

    if (hovered && !pan && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && brief) {
            if (hit) {
                removeCurvePoint(draftTerrain(), *hit);
                commitTerrain("terrain point");
                curveHover.reset();
                message = "Point deleted.";
            } else if (const auto line = activeIndex(*brief)) {
                if (addCurvePoint(draftTerrain(), *line, point)) {
                    commitTerrain("terrain point");
                    message = "Point added.";
                } else {
                    terrainDraft.reset();
                    message =
                        "Another point of this line is right above or below; add it further left or right.";
                }
            } else {
                message = "Select a line first (click it), then double-click empty space to add a point.";
            }
            return;
        }
        if (hit) {
            curveDrag = hit;
            activeCurve = brief->curves[hit->curve].id;
            draftTerrain();
            dirtyCanvas = true;
            return;
        }
        if (drawMode || io.KeyShift) {
            trail = Ring{point};
            dirtyCanvas = true;
            return;
        }
        panFromClick(point);
        return;
    }

    if (curveDrag) {
        if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            auto& edited = draftTerrain();
            const WorldPoint before = edited.curves.at(curveDrag->curve).points.at(curveDrag->index);
            moveCurvePoint(edited, *curveDrag, point);
            const WorldPoint after = edited.curves[curveDrag->curve].points[curveDrag->index];
            if (before.x != after.x || before.y != after.y) {
                terrainPreview.request(edited, prkos::TerrainDetail::Preview, nullptr, visibleView(),
                                       session.document().contentBounds());
                dirtyCanvas = true;
            }
        } else {
            curveDrag.reset();
            commitTerrain("terrain point");
        }
    }

    if (trail) {
        if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            const WorldPoint last = trail->back();
            if (std::hypot(point.x - last.x, point.y - last.y) > trailStep * scale * metresPerPixel) {
                trail->push_back(point);
                dirtyCanvas = true;
            }
        } else {
            auto curve = strokeToCurve(*trail, brief ? *brief : defaultTerrain(extent()));
            trail.reset();
            dirtyCanvas = true;
            if (curve.empty()) {
                message = "Draw a line at least 1.25 m long, from left to right.";
            } else {
                auto document = session.document(); // a copy, only to choose the new line's identifier
                activeCurve = document.allocateId("walk");
                draftTerrain().curves.push_back({activeCurve, std::move(curve)});
                commitTerrain("terrain line");
                message = "New level drawn. Drag its points to shape it.";
            }
        }
    }
}

void LevelEditor::drawTerrain(SDL_Renderer* renderer, const prkos::Camera& camera,
                              const prkos::Viewport& view, bool lit) {
    terrainPrepared = false;
    rockUploads = 0;
    if (terrainDraft && previewTerrain) {
        // During a gesture the quick preview stands in for the painted rock, which is a step behind.
        color(renderer, previewRock);
        const auto rings = collisionOutline(*previewTerrain);
        fillSilhouette(renderer, rings, camera, view);
        color(renderer, outline);
        for (const auto& ring : rings) {
            for (size_t i = 0; i < ring.size(); ++i) {
                const auto a = camera.project(ring[i], view),
                           b = camera.project(ring[(i + 1) % ring.size()], view);
                checkSdl(SDL_RenderLine(renderer, float(a.x), float(a.y), float(b.x), float(b.y)),
                         "Outline the preview");
            }
        }
        return;
    }
    if (lit && terrainLayer) {
        terrainLayer->setDetail(appearance.detail);
        // also without terrain, so that it reports itself complete
        rockUploads += terrainLayer->prepare(camera, view).uploaded;
        terrainPrepared = true;
    } else if (const auto& terrain = session.terrain(); !lit && terrain) {
        color(renderer, previewRock);
        fillSilhouette(renderer, collisionOutline(*terrain), camera, view);
    }
}

void LevelEditor::drawEarthworks(const prkos::Camera& camera, const prkos::Viewport& view) {
    earthPrepared = false;
    if (earthLayer && !(terrainDraft && previewTerrain)) {
        earthLayer->setDetail(appearance.detail);
        rockUploads += earthLayer->prepare(camera, view).uploaded;
        earthPrepared = true;
    }
}

prkos::paint::Backdrop LevelEditor::backdrop() const {
    prkos::paint::Backdrop rock;
    if (terrainPrepared) {
        rock.behind = terrainLayer->quads();
    }
    if (earthPrepared) {
        rock.front = earthLayer->quads();
    }
    rock.daylight = light;
    rock.cut = buildingCut;
    rock.buildings = buildingVertices;
    return rock;
}

void LevelEditor::drawTerrainGuides(SDL_Renderer* renderer, const prkos::Camera& camera,
                                    const prkos::Viewport& view, float scale) {
    if (tool != Tool::Terrain) {
        return;
    }
    SDL_BlendMode previous{};
    SDL_GetRenderDrawBlendMode(renderer, &previous);
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    const float px = scale; // one display point in drawable pixels
    auto project = [&](WorldPoint p) { return camera.project(p, view); };
    auto projected = [&](const Ring& ring) {
        std::vector<PixelPoint> points;
        points.reserve(ring.size());
        for (const WorldPoint p : ring) {
            points.push_back(project(p));
        }
        return points;
    };
    const prkos::TerrainBrief* brief = visibleTerrain();
    const auto content = session.document().contentBounds();
    const auto shownBrief = brief ? *brief : defaultTerrain(content);
    const auto reach = prkos::terrainExtent(shownBrief, content); // as far as the ground goes
    dashed(renderer, project({reach.left, shownBrief.groundY}), project({reach.right, shownBrief.groundY}),
           6 * px, 5 * px, px, groundLine);

    const auto& terrain = session.terrain();
    if (showWalks && terrain && !terrainDraft) {
        // What characters walk on: the rock's tops outside what the buildings take, their floors, the paths.
        for (const auto& walk : session.builtGround().walks) {
            const auto points = projected(walk.points);
            polyline(renderer, points, 5 * px, walkShadow);
            polyline(renderer, points, 2.5f * px, walkLine);
        }
    }
    if (brief) {
        const auto active = activeIndex(*brief);
        const double step = std::max(2 * px / camera.pixelsPerMeter(view), .02);
        for (size_t c = 0; c < brief->curves.size(); ++c) {
            const auto& curve = brief->curves[c];
            const bool on = active == c;
            SDL_Color colour = curveColours[c % std::size(curveColours)];
            colour.a = on ? 255 : 178;
            polyline(renderer, projected(sampleCurve(curve.points, step, brief->groundY)),
                     (on ? 2.2f : 1.4f) * px, colour);
            for (size_t i = 0; i < curve.points.size(); ++i) {
                const CurvePoint here{c, i};
                const bool dragged = curveDrag == here, hovering = curveHover == here;
                const double radius = (dragged || hovering ? 7 : on ? 5 : 4) * px;
                const auto centre = project(curve.points[i]);
                disc(renderer, centre, radius, dragged ? dragFill : hovering ? hoverFill : pointFill);
                polyline(renderer, circlePoints(centre, radius), 1.5f * px, colour, true);
            }
        }
        for (const WorldPoint end : joinedEnds(*brief)) {
            polyline(renderer, circlePoints(project(end), 9 * px), 2 * px, joinedEnd, true);
        }
    }
    if (trail && trail->size() > 1) {
        const auto points = projected(*trail);
        for (size_t i = 1; i < points.size(); ++i) {
            polyline(renderer, {points[i - 1], points[i]}, 2 * px, trailColour);
        }
    }
    SDL_SetRenderDrawBlendMode(renderer, previous);
}

void LevelEditor::inspectView() {
    section("VIEW");
    // A slider edits a draft: the rooms follow at once, the rock is built for the view on release.
    prkos::Perspective shown = visibleView();
    auto changed = [&] {
        viewDraft = shown;
        dirtyCanvas = true;
    };
    auto commitWhenReleased = [&] {
        if (ImGui::IsItemDeactivated()) {
            commitView();
        }
    };
    float degrees = float(shown.viewDeg());
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
    if (ImGui::SliderFloat("##view", &degrees,
                           float(prkos::Perspective{.rise = prkos::Perspective::minimumRise}.viewDeg()),
                           float(prkos::Perspective{.rise = prkos::Perspective::maximumRise}.viewDeg()),
                           "Seen from above: %.1f deg")) {
        shown.rise = std::round(prkos::Perspective::riseOf(degrees) * 1000) / 1000;
        changed();
    }
    traceItem("View angle");
    tip("How steeply the world is seen from above. Steeper shows more of every upper face: the walkable "
        "tops of the rock and the floors and roofs of rooms. Saved with the level.");
    commitWhenReleased();
    float sun = float(shown.sunDeg);
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
    if (ImGui::SliderFloat("##sun", &sun, float(prkos::Perspective::minimumSunDeg),
                           float(prkos::Perspective::maximumSunDeg), "Sun from the vertical: %.0f deg")) {
        shown.sunDeg = std::round(sun);
        changed();
    }
    traceItem("Sun angle");
    tip("Where the sunlight comes from, for the rock and the rooms alike: positive from the left. Saved "
        "with the level.");
    commitWhenReleased();
    if (button("Default view", "Seen from 10 degrees, sun 25 degrees from the left.",
               visibleView() != prkos::Perspective{}, "The level already has the default view.")) {
        viewDraft = prkos::Perspective{};
        commitView();
    }
    if (pendingView) {
        ImGui::TextDisabled("Building the rock for the new view...");
    }
}

void LevelEditor::inspectTerrain() {
    const auto& doc = session.document();
    if (!doc.terrain) {
        ImGui::TextWrapped("This level has no rock terrain yet.");
        ImGui::Spacing();
        if (button("Add terrain", "Create a rock terrain under the level: flat ground to begin with. Draw "
                                  "lines with the Terrain tool (T) to shape it.")) {
            editStart = SDL_GetTicksNS();
            session.setTerrain(defaultTerrain(extent()));
            editName = "terrain";
            tool = Tool::Terrain;
            needsFit = true;
            message = "Terrain added. Shift+drag (or Draw) to draw a level of rock.";
        }
        return;
    }
    // Every control edits a draft; the draft is generated in the background while a slider moves and
    // committed as one undo step when the control is released.
    const prkos::TerrainBrief shown = *visibleTerrain(); // a copy: a commit below replaces the draft
    auto commitWhenReleased = [&](const char* what) {
        if (ImGui::IsItemDeactivated()) {
            commitTerrain(what);
        }
    };
    // A slider of one parameter (`id` names it for tests); the snapped value while it moves.
    auto slider = [&](const prkos::TerrainControl& control, double current, const std::string& id,
                      const char* suffix) -> std::optional<double> {
        float value = float(current);
        bool changed;
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
        if (control.step >= 1) {
            int number = int(std::lround(value));
            changed =
                ImGui::SliderInt(("##" + id).c_str(), &number, int(control.minimum), int(control.maximum),
                                 (std::string(control.label) + ": %d" + suffix).c_str());
            value = float(number);
        } else {
            changed = ImGui::SliderFloat(("##" + id).c_str(), &value, float(control.minimum),
                                         float(control.maximum),
                                         (std::string(control.label) + ": %.2f" + suffix).c_str());
        }
        traceItem(id.c_str());
        if (!changed) {
            return std::nullopt;
        }
        return std::clamp(control.minimum +
                              std::round((value - control.minimum) / control.step) * control.step,
                          control.minimum, control.maximum);
    };
    auto preview = [&] {
        terrainPreview.request(*terrainDraft, prkos::TerrainDetail::Preview, nullptr, visibleView(),
                               session.document().contentBounds());
        dirtyCanvas = true;
    };
    if (const auto& terrain = session.terrain()) {
        ImGui::TextDisabled("%.0f ms  |  %zu of %zu pieces  |  %zu outlines  |  %zu walkable lines",
                            terrain->piecesMs + terrain->joinMs + terrain->surveyMs, terrain->piecesBuilt,
                            terrain->pieces.size(), terrain->ground.solids.size(),
                            terrain->ground.walks.size());
    }

    section("LEVELS");
    ImGui::Checkbox("Draw mode", &drawMode);
    traceItem("Draw mode");
    tip("Dragging on empty space draws a new level of the terrain. Without it, Shift+drag draws and a plain "
        "drag pans. D");
    ImGui::SameLine();
    ImGui::Checkbox("Walkable", &showWalks);
    tip("Show the lines a character can walk on: the tops of the rock the generator found, less where "
        "buildings set into it take it, the buildings' floors and the drawn paths.");
    if (shown.curves.empty()) {
        ImGui::TextWrapped("No lines: the terrain is flat ground. Draw a line to raise rock.");
    }
    for (size_t c = 0; c < shown.curves.size(); ++c) {
        const auto& curve = shown.curves[c];
        const auto& colour = curveColours[c % std::size(curveColours)];
        ImGui::PushID(int(c));
        ImGui::ColorButton("##colour", {colour.r / 255.f, colour.g / 255.f, colour.b / 255.f, 1},
                           ImGuiColorEditFlags_NoTooltip, {12, 12});
        ImGui::SameLine();
        const std::string label =
            prkos::idText(curve.id) + "  (" + std::to_string(curve.points.size()) + " points)";
        if (ImGui::Selectable(label.c_str(), curve.id == activeCurve)) {
            activeCurve = curve.id;
            tool = Tool::Terrain;
            dirtyCanvas = true;
        }
        ImGui::PopID();
    }
    if (button("Delete line", "Delete the selected line. Delete", !activeCurve.empty() && activeIndex(shown),
               "Select a line first: click it on the canvas or in the list.")) {
        settleTerrain();
        session.erase(activeCurve);
        activeCurve.clear();
        editName = "terrain line";
        message = "Line deleted.";
    }

    if (const auto index = activeIndex(shown)) {
        section("SELECTED LINE");
        const prkos::Id& id = shown.curves[*index].id;
        ImGui::TextWrapped("The rock under %s: values of its own change its coves, arches, legs, holes, "
                           "benches and the cave it is the floor of, and leave those of the other lines as "
                           "they are.",
                           prkos::idText(id).c_str());
        for (const auto& control : prkos::terrainCurveControls) {
            const bool own = shown.setsCurveParameter(id, control.name);
            if (const auto value = slider(control, shown.curveParameter(id, control.name),
                                          "line " + std::string(control.name), own ? "" : "  (terrain)")) {
                draftTerrain().setCurveParameter(id, control.name, *value);
                preview();
            }
            tip(own ? "This line's own value."
                    : "The terrain's value: moving the slider gives the line its own.");
            commitWhenReleased("terrain line shape");
        }
        if (button("Terrain's values", "Give the line the terrain's values again (SHAPE).",
                   shown.curveParameters.contains(id), "The line has no values of its own.")) {
            draftTerrain().curveParameters.erase(id);
            commitTerrain("terrain line shape");
        }
    }

    section("SEED");
    int seed = int(shown.seed);
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * .49f);
    if (ImGui::InputInt("##seed", &seed, 1, 100)) {
        draftTerrain().seed = std::uint32_t(seed);
        terrainPreview.request(*terrainDraft, prkos::TerrainDetail::Preview, nullptr, visibleView(),
                               session.document().contentBounds());
    }
    tip("The same seed always gives the same rock.");
    commitWhenReleased("terrain seed");
    ImGui::SameLine();
    if (button("New seed", "Roll a different rock for the same lines.")) {
        draftTerrain().seed = std::random_device{}() % 1000000;
        commitTerrain("terrain seed");
    }

    section("SHAPE");
    for (const auto& control : prkos::terrainControls) {
        if (const auto value =
                slider(control, shown.parameter(control.name), std::string(control.name), "")) {
            draftTerrain().setParameter(control.name, *value);
            preview();
        }
        commitWhenReleased("terrain shape");
    }
    if (button("Default shape", "Set every shape parameter back to the generator's default.",
               !shown.parameters.empty(), "Every parameter already has its default.")) {
        draftTerrain().parameters.clear();
        commitTerrain("terrain shape");
    }

    section("GROUND");
    ImGui::TextWrapped(
        "Everything below the ground line is solid, under the lines and under the whole level. "
        "A line may rise at most %.0f m above it.",
        prkos::terrainMaximumRiseM);
    double ground = shown.groundY;
    if (toolkit::inputNumber("Ground line", ground)) {
        draftTerrain() = shown;
        terrainDraft->groundY = ground;
        commitTerrain("terrain ground");
    }
    ImGui::Spacing();
    if (button("Remove terrain", "Delete the rock and its lines. Undo brings them back.")) {
        settleTerrain();
        session.setTerrain(std::nullopt);
        activeCurve.clear();
        editName = "terrain";
        message = "Terrain removed.";
    }
}

const char* LevelEditor::toolHint() const {
    switch (tool) {
    case Tool::Terrain:
        return drawMode
                   ? "Draw: drag a line from left to right; it becomes a new level of rock. Points can still "
                     "be dragged."
                   : "Terrain: drag points  |  Shift+drag = draw a new level  |  click a line = select  |  "
                     "double-click = add point  |  double-click or right-click a point = delete";
    case Tool::Select:
        return "Select: click an element  |  drag it to move  |  drag empty space = pan  |  Alt+click = "
               "insert vertex  |  double-click a tunnel = insert point  |  Ctrl+click = group";
    case Tool::Surface:
        return "Surface: drag once for a straight deck, or click its vertices one by one  |  Enter = finish  "
               "|  "
               "Esc = cancel";
    case Tool::Anchor:
        return "Mount: click a bearing point below a deck";
    case Tool::Reserve:
        return "Reserve: drag a rectangle to keep construction out of it";
    case Tool::Region:
        return "Region: drag a rectangle to create a room  |  select it to move, drag its edges to resize";
    case Tool::Building:
        switch (buildingMode) {
        case BuildingMode::Room:
            return "Room: drag a rectangle = new room  |  drag a room = move  |  drag an edge or corner = "
                   "resize  |  double-click a wall = open it  |  Alt = no snapping  |  Delete = remove  |  B "
                   "= "
                   "next mode";
        case BuildingMode::Opening:
            return "Opening: click a wall, partition, deck or roof = open it  |  drag an opening = move  |  "
                   "drag "
                   "an end = resize  |  Delete = close or remove  |  B = next mode";
        case BuildingMode::Tunnel:
            return "Tunnel: click = point  |  double-click or Enter = finish  |  Backspace = take back a "
                   "point  "
                   "|  Esc = cancel  |  Shift = 15 deg steps  |  Alt = no snapping  |  click a tunnel = "
                   "branch";
        case BuildingMode::Platform:
            return "Platform: click = point of the top  |  double-click or Enter = finish  |  Backspace = "
                   "take "
                   "back a point  |  Esc = cancel  |  Shift = 15 deg steps  |  Alt = no snapping  |  drag a "
                   "point = move it, the supports follow";
        }
        return "";
    }
    return "";
}
} // namespace foundry
