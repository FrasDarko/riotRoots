#include "levelEditor.hpp"
#include "editing/boxEditing.hpp"
#include "editing/roomPlacement.hpp"
#include "prkos/runtime/levelScene.hpp"
#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <fstream>
#include <limits>
#include <numbers>
#include <sstream>
namespace foundry {
namespace {
using prkos::WorldPoint;
using prkos::organic::Ring;
double distance(WorldPoint a, WorldPoint b) {
    return std::hypot(a.x - b.x, a.y - b.y);
}
double segmentDistance(WorldPoint p, WorldPoint a, WorldPoint b) {
    const auto dx = b.x - a.x, dy = b.y - a.y;
    const double t = std::clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / (dx * dx + dy * dy), 0., 1.);
    return distance(p, {a.x + t * dx, a.y + t * dy});
}
} // namespace
prkos::LevelDocument LevelEditor::readLevel(const std::filesystem::path& path) {
    auto level = prkos::LevelDocument::load(path);
    level.setRegionsAside();
    return level;
}
std::string LevelEditor::openedMessage() const {
    const auto& doc = session.document();
    std::string text = "Opened " + file.filename().string();
    if (!doc.regionsAside.empty()) {
        text += "  |  Rooms of the earlier generator are not shown; the level keeps them";
    }
    if (!doc.retainedFields().empty()) {
        text += "  |  See preserved fields in the inspector";
    }
    return text;
}
LevelEditor::LevelEditor(const char* filename, SDL_Window* window, Graphics& graphics)
    : ui(window, graphics.drawTarget()) {
    if (filename) {
        file = filename;
        session.replace(readLevel(file));
        message = openedMessage();
        const auto& doc = session.document();
        // A level that is only rock, or only buildings, so far: start where the work is.
        if (doc.authored.paths.empty()) {
            const bool buildings =
                !doc.buildingRooms.empty() || !doc.buildingTunnels.empty() || !doc.buildingPlatforms.empty();
            if (doc.terrain && !buildings) {
                tool = Tool::Terrain;
                focusTerrain = true;
            } else if (!doc.terrain && buildings) {
                tool = Tool::Building;
                focusBuildings = true;
            }
        }
    }
}
void LevelEditor::cancelGesture() {
    dirtyCanvas |= dragging || !draft.empty() || curveDrag || trail || terrainDraft || roomDraft ||
                   openingDraft || windowDraft || tunnelDraft || tunnelPreview || platformDraft ||
                   platformPreview;
    draft.clear();
    roomDraft.reset();
    openingDraft.reset();
    windowDraft.reset();
    windowGrab = false;
    if (!selectedWindow()) {
        chosenWindow.reset(); // it was being drawn, or undone
    }
    tunnelDraft.reset();
    tunnelPreview.reset();
    platformDraft.reset();
    platformPreview.reset();
    dirtyCanvas |= openingPreview.has_value();
    openingPreview.reset();
    tunnelGrab.reset();
    tunnelSnap = {};
    platformGrab.reset();
    platformSnap = {};
    draftCast.clear();
    // A terrain gesture or slider in progress is dropped with its preview; nothing was committed yet.
    curveDrag.reset();
    trail.reset();
    if (terrainDraft) {
        dropTerrainDraft();
    }
    firstStroke = false;
    roundingPreview.reset();
    shapePreview.reset();
    shapeHandle.reset();
    vertex.reset();
    dragging = false;
}
bool LevelEditor::confirm(std::string requested) {
    if (!session.dirty() || confirmation == requested) {
        confirmation.clear();
        return true;
    }
    confirmation = std::move(requested);
    showConfirmation = true;
    message = "Unsaved changes.";
    return false;
}
void LevelEditor::selectAt(WorldPoint point, double tolerance, bool inspectFields) {
    chosenOpening.reset();
    chosenWindow.reset();
    tunnelPoint.reset();
    platformPoint.reset();
    auto previous = std::move(selected);
    selected.clear();
    fieldSelection.clear();
    resizeEdges = 0;
    kind = Kind::None;
    dirtyCanvas = true;
    vertex.reset();
    origin = point;
    double best = tolerance;
    const auto& paths = session.document().authored.paths;
    auto pickSurface = [&](const auto& id, double d) {
        if (d <= best) {
            best = d;
            selected = id;
            kind = Kind::Surface;
        }
    };
    // The path used for building remains selectable at rounded corners and on rejected routes.
    for (const auto& [key, island] : session.islands().assemblies()) {
        for (const auto& path : island.input.paths) {
            for (size_t i = 1; i < path.points.size(); ++i) {
                pickSurface(path.id, segmentDistance(point, path.points[i - 1], path.points[i]));
            }
        }
    }
    for (const auto& path : paths) {
        for (const auto handle : path.points) {
            pickSurface(path.id, distance(point, handle));
        }
        if (path.id == selected) {
            draft = path.points;
        }
    }
    for (const auto& anchor : session.document().authored.anchors) {
        const auto d = distance(point, anchor.position);
        if (d <= best) {
            best = d;
            selected = anchor.id;
            kind = Kind::Anchor;
        }
    }
    for (const auto& reservation : session.document().authored.reservations) {
        const auto& b = reservation.bounds;
        const double x = std::clamp(point.x, b.left, b.right), y = std::clamp(point.y, b.top, b.bottom);
        const auto d = std::min({distance(point, {x, b.top}), distance(point, {x, b.bottom}),
                                 distance(point, {b.left, y}), distance(point, {b.right, y})});
        if (d <= best) {
            best = d;
            selected = reservation.id;
            kind = Kind::Reservation;
        }
    }
    if (kind == Kind::Anchor || kind == Kind::Reservation) {
        draft.clear();
        focusSelection = true;
        dragging = true;
        return;
    }
    if (selected.empty() && inspectFields) {
        // Diagnostic marks select their authored owner without starting a drag on a fitted joint.
        for (const auto& [key, assembly] : session.islands().assemblies()) {
            for (const auto& socket : assembly.input.sockets) {
                const double d = distance(point, socket.root.position);
                if (d > best) {
                    continue;
                }
                const auto it = std::ranges::find(assembly.world->decisions, socket.path,
                                                  &prkos::organic::Decision::pathId);
                if (it != assembly.world->decisions.end() &&
                    std::ranges::find(it->anchors, socket.root.id) != it->anchors.end()) {
                    best = d;
                    selected = socket.path;
                    kind = Kind::Surface;
                }
            }
        }
        if (!selected.empty()) {
            focusSelection = true;
            return;
        }
    }
    // A tunnel's line and handles and a platform's top before the rooms and openings they reach; a
    // tunnel's clear space and a platform's slab after them.
    if (selected.empty() && (pickBuildingTunnel(point, tolerance, previous, false) ||
                             pickBuildingPlatform(point, tolerance, previous, false) ||
                             pickBuildingRoom(point, tolerance, previous) ||
                             pickBuildingTunnel(point, tolerance, previous, true) ||
                             pickBuildingPlatform(point, tolerance, previous, true))) {
        return;
    }
    if (selected.empty()) {
        return;
    }
    // Prefer a handle on the selected line over a translation within the same hit radius.
    best = tolerance;
    for (size_t i = 0; i < draft.size(); ++i) {
        auto d = distance(point, draft[i]);
        if (d <= best) {
            best = d;
            vertex = i;
        }
    }
    focusSelection = true;
    dragging = true;
}
Ring LevelEditor::preview() const {
    auto points = draft;
    for (size_t i = 0; i < points.size(); ++i) {
        if (!vertex || i == *vertex) {
            points[i].x += pointer.x - origin.x;
            points[i].y += pointer.y - origin.y;
        }
    }
    return points;
}
prkos::organic::Bounds LevelEditor::regionPreview(prkos::organic::Bounds b) const {
    return dragBox(b, resizeEdges, {pointer.x - origin.x, pointer.y - origin.y});
}
void LevelEditor::accept(prkos::Camera& camera, Graphics& graphics) {
    if (prompt == Prompt::Seed) {
        std::uint32_t seed{};
        auto [end, error] = std::from_chars(input.data(), input.data() + input.size(), seed);
        if (input.empty() || error != std::errc{} || end != input.data() + input.size()) {
            throw std::invalid_argument("Enter a whole number from 0 to 4294967295");
        }
        session.setSeed(seed);
        editName = "seed";
        message = "Seed changed";
    } else if (prompt == Prompt::Open) {
        session.replace(readLevel(input));
        deferredEdit = nullptr;
        file = input;
        selected.clear();
        fit(camera, canvasView);
        message = openedMessage();
    } else if (prompt == Prompt::Report) {
        refreshSurvey();
        std::ofstream report;
        report.exceptions(std::ios::badbit | std::ios::failbit);
        report.open(input);
        report << survey.report();
        report.close();
        message = "Exported measured space.";
    } else if (prompt == Prompt::Image) {
        auto* renderer = graphics.drawTarget();
        checkSdl(SDL_SetRenderTarget(renderer, canvas.get()), "Read metric canvas");
        SdlOwner<SDL_Surface, SDL_DestroySurface> pixels(SDL_RenderReadPixels(renderer, nullptr));
        checkSdl(SDL_SetRenderTarget(renderer, nullptr), "Restore editor backbuffer");
        checkSdl(bool(pixels) && SDL_SavePNG(pixels.get(), input.c_str()), "Save canvas PNG");
        message = "Exported canvas PNG.";
    } else if (prompt == Prompt::Save) {
        session.document().save(input);
        session.markSaved();
        file = input;
        message = "Saved " + file.filename().string();
    }
    prompt = Prompt::None;
}
void LevelEditor::placeLamp() {
    appearance.lamps.clear();
    if (lampOn) {
        appearance.lamps.push_back(lamp);
    }
    dirtyCanvas = true;
}
void LevelEditor::action(SDL_Keycode key, prkos::Camera& camera, bool saveAs) try {
    settleTerrain(); // a terrain edit still generating applies before any command
    if (!materialAvailable && (key == SDLK_M || key == SDLK_H || key == SDLK_K)) {
        message = "Material inspection requires GPU paint and a supported material set.";
        return;
    }
    editStart = SDL_GetTicksNS();
    // Inspection is transient: changing the lamp or a diagnostic during a gesture preserves its draft.
    if (key == SDLK_M) {
        appearance.view =
            static_cast<prkos::paint::View>((int(appearance.view) + 1) % int(prkos::paint::View::Count));
        dirtyCanvas = true;
        message = prkos::paint::viewName(appearance.view);
        return;
    }
    if (key == SDLK_K) {
        lampOn = !lampOn;
        placeLamp();
        message = lampOn ? "Lamp on: it follows the pointer" : "Lamp off";
        return;
    }
    if (key == SDLK_G) {
        dirtyCanvas = true;
        overlays = !overlays;
        message = overlays ? "Structural guides visible" : "Structural guides hidden";
        return;
    }
    if (key == SDLK_H) {
        dirtyCanvas |= appearance.view == prkos::paint::View::Lit ||
                       appearance.view == prkos::paint::View::Grayscale ||
                       appearance.view == prkos::paint::View::Normal;
        appearance.relief = 1 - appearance.relief;
        message = appearance.relief ? "Material relief enabled" : "Material relief disabled";
        return;
    }
    if (key == SDLK_RETURN && tool == Tool::Surface) {
        auto points = draft;
        if (points.size() >= 2 && points.front().x > points.back().x) {
            std::reverse(points.begin(), points.end());
        }
        selected = session.addSurface(std::move(points));
        kind = Kind::Surface;
        editName = "draw";
        cancelGesture();
        message = "Surface committed";
        return;
    }
    if (key == SDLK_RETURN && tunnelDraft) {
        finishTunnelDraft();
        return;
    }
    if (key == SDLK_RETURN && platformDraft) {
        finishPlatformDraft();
        return;
    }
    if (key == SDLK_BACKSPACE) {
        retractTunnelPoint();
        retractPlatformPoint();
        return;
    }
    if (key == SDLK_ESCAPE) {
        cancelGesture();
        confirmation.clear();
        help = false;
        drawMode = false;
        message = "Gesture cancelled";
        return;
    }
    if (key == SDLK_D) {
        drawMode = !drawMode;
        if (drawMode) {
            tool = Tool::Terrain;
        }
        dirtyCanvas = true;
        message = drawMode ? "Draw mode: drag a line from left to right to add a level of rock."
                           : "Draw mode off: drag points, Shift+drag draws.";
        return;
    }
    if (key != SDLK_W && key != SDLK_TAB && key != SDLK_F1 && key != SDLK_HOME && key != SDLK_F) {
        cancelGesture();
    }
    if (key != SDLK_N && key != SDLK_O) {
        confirmation.clear();
    }
    if (key == SDLK_DELETE && group.size() > 1) {
        message = "Select a single authored owner to delete.";
        return;
    }
    if (key == SDLK_N || key == SDLK_O || key == SDLK_Z || key == SDLK_Y || key == SDLK_DELETE ||
        key == SDLK_P || key == SDLK_A || key == SDLK_B || key == SDLK_R) {
        group.clear();
        selectedVertex.reset();
    }
    switch (key) {
    case SDLK_V:
        tool = Tool::Select;
        message = "Click to select.";
        break;
    case SDLK_P:
        tool = Tool::Surface;
        message = "Draw in either horizontal direction. Enter finishes the surface.";
        break;
    case SDLK_A:
        pinMount = false;
        tool = Tool::Anchor;
        message = "Click below a deck to place a structural mount.";
        break;
    case SDLK_B:
        // Pressed again, the Building tool goes on to its next mode: rooms, openings, tunnels, platforms.
        chooseBuildingMode(tool != Tool::Building                  ? buildingMode
                           : buildingMode == BuildingMode::Room    ? BuildingMode::Opening
                           : buildingMode == BuildingMode::Opening ? BuildingMode::Tunnel
                           : buildingMode == BuildingMode::Tunnel  ? BuildingMode::Platform
                                                                   : BuildingMode::Room);
        break;
    case SDLK_R:
        tool = Tool::Reserve;
        message = "Drag across the area to protect.";
        break;
    case SDLK_T:
        tool = Tool::Terrain;
        inspector = true;
        focusTerrain = true;
        dirtyCanvas = true;
        message = session.document().terrain
                      ? "Drag the points of a line to shape the rock."
                      : "Shift+drag (or Draw mode, D) to draw the first level of rock.";
        break;
    case SDLK_W:
        why = !why;
        inspector = true;
        focusSelection = true;
        dirtyCanvas = true;
        break;

    case SDLK_F1:
        help = !help;
        break;
    case SDLK_HOME:
    case SDLK_F:
        fit(camera, canvasView);
        dirtyCanvas = true;
        break;
    case SDLK_DELETE:
        if (tool == Tool::Terrain) {
            const auto* brief = visibleTerrain();
            if (!brief || !activeIndex(*brief)) {
                message = "Select a line to delete: click it.";
                break;
            }
            session.erase(activeCurve);
            activeCurve.clear();
            editName = "terrain line";
            message = "Line deleted.";
            break;
        }
        if (!fieldSelection.empty() && why) {
            message = "Select the owning region to delete it. Field corrections have Reset to Auto.";
            break;
        }
        if (chosenOpening) {
            deleteBuildingOpening();
            break;
        }
        if (chosenWindow) {
            deleteBuildingWindow();
            break;
        }
        if (kind == Kind::BuildingTunnel) {
            deleteBuildingTunnel();
            break;
        }
        if (kind == Kind::BuildingPlatform) {
            deleteBuildingPlatform();
            break;
        }
        if (selected.empty()) {
            message = "Select an element to remove.";
            break;
        }
        session.erase(selected);
        selected.clear();
        kind = Kind::None;
        editName = "delete";
        message = "Element removed";
        break;
    case SDLK_Z:
        if (session.undo()) {
            editName = "undo";
            message = "Edit undone";
        } else {
            message = "No earlier edit";
        }
        break;
    case SDLK_Y:
        if (session.redo()) {
            editName = "redo";
            message = "Edit restored";
        } else {
            message = "No later edit";
        }
        break;
    case SDLK_N:
        if (confirm("New")) {
            session.replace({});
            deferredEdit = nullptr;
            selected.clear();
            file.clear();
            fit(camera, canvasView);
            message = "Empty document";
        }
        break;
    case SDLK_O:
        if (confirm("Open")) {
            prompt = Prompt::Open;
            input.clear();
            message = "Enter the path of an existing level.";
        }
        break;
    case SDLK_F2:
        if (file.empty() || saveAs) {
            prompt = Prompt::Save;
            input = file.string();
            message = "Enter the destination for this level.";
        } else {
            session.document().save(file);
            session.markSaved();
            message = "Saved " + file.filename().string();
        }
        break;
    case SDLK_S:
        prompt = Prompt::Seed;
        input = std::to_string(session.document().authored.seed);
        message = "Changing the seed regenerates all affected structures.";
        break;
    }
    if (prompt != Prompt::None) {
        showPrompt = true;
    }
} catch (const std::exception& error) {
    message = error.what();
}
bool LevelEditor::event(const SDL_Event& event) {
    ui.process(event);
    if (event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED || event.type == SDL_EVENT_QUIT) {
        try {
            settleTerrain(); // closing right after a terrain edit still counts it as unsaved work
        } catch (const std::exception& error) {
            message = error.what();
        }
        if (!session.dirty()) {
            closeApproved = true;
            return false;
        }
        confirmation = "Close";
        showConfirmation = true;
    }
    if (event.type == SDL_EVENT_WINDOW_FOCUS_LOST) {
        cancelGesture();
    }
    return true;
}
void LevelEditor::presented(double frameMs, bool trace) {
    if (editName) {
        deferredEdit = renderStats.pending ? editName : nullptr;
        deferredStart = editStart;
    }
    if (deferredEdit && !renderStats.pending && renderStats.visible &&
        appearance.view == prkos::paint::View::Lit) {
        if (trace) {
            SDL_Log("full_edit=%s total_ms=%.4f", deferredEdit,
                    double(SDL_GetTicksNS() - deferredStart) / 1e6);
        }
        deferredEdit = nullptr;
    }
    if (editName && trace) {
        const auto& s = session.stats();
        SDL_Log("edit=%s generated=%zu reused=%zu document_ms=%.4f dependency_ms=%.4f generation_ms=%.4f "
                "union_ms=%.4f visualization_ms=%.4f total_ms=%.4f paint_ready=%d",
                editName, s.generated, s.reused, session.documentMs(), s.dependencyMs, s.generationMs,
                s.unionMs, frameMs, double(SDL_GetTicksNS() - editStart) / 1e6, !renderStats.pending);
    }
    if (trace && repainted && (editName || dragging || renderStats.mapUploads)) {
        SDL_Log("material=%s mask_ms=%.4f uv_ms=%.4f decode_ms=%.4f upload_ms=%.4f submit_ms=%.4f "
                "display_ms=%.4f builds=%zu reuse=%zu visible=%zu draws=%zu texture_uploads=%zu",
                editName ? editName : (dragging ? "drag" : "maps"), renderStats.maskMs, renderStats.uvMs,
                renderStats.decodeMs, renderStats.uploadMs, renderStats.frameMs, frameMs, renderStats.builds,
                renderStats.reused, renderStats.visible, renderStats.draws, renderStats.mapUploads);
    }
    if (trace) {
        SDL_Log("workspace scene_repaint=%d scene_ms=%.4f ui_ms=%.4f revision=%llu prompt=%d tool=%d "
                "material_draws=%zu",
                repainted, sceneMs, uiMs, static_cast<unsigned long long>(session.currentRevision()),
                int(prompt), int(tool), repainted ? renderStats.draws : size_t{});
    }
    editName = nullptr;
}
void LevelEditor::captureCanvas(Graphics& graphics, prkos::Camera& camera, const prkos::Viewport& view,
                                double widthM, bool trace, const prkos::paint::Appearance& look,
                                bool diagnostics, bool section) {
    appearance = look;
    camera.zoom = 1.;
    camera.zoom = view.pixelWidth / (widthM * camera.pixelsPerMeter(view));
    measureScale = true;
    overlays = diagnostics;
    why = diagnostics;
    showGrid = false;
    updateTerrain(graphics);
    drawCanvas(graphics, camera, view, 1.f, section);
    if (trace) {
        SDL_Log("capture visible=%zu builds=%zu reused=%zu draws=%zu vertices=%zu mesh_bytes=%zu "
                "texture_bytes=%zu mask_ms=%.4f uv_ms=%.4f decode_ms=%.4f upload_ms=%.4f frame_ms=%.4f "
                "pending=%d",
                renderStats.visible, renderStats.builds, renderStats.reused, renderStats.draws,
                renderStats.vertices, renderStats.meshBytes, renderStats.textureBytes, renderStats.maskMs,
                renderStats.uvMs, renderStats.decodeMs, renderStats.uploadMs, renderStats.frameMs,
                renderStats.pending);
    }
}
void LevelEditor::drawCanvas(Graphics& graphics, const prkos::Camera& camera, const prkos::Viewport& view,
                             float scale, bool section) {
    auto* renderer = graphics.drawTarget();
    color(renderer, {18, 27, 33, 255});
    checkSdl(SDL_RenderClear(renderer), "Clear canvas");
    rejectionLabels.clear();
    canvasNotes.clear();
    auto line = [&](WorldPoint a, WorldPoint b) {
        const auto p = camera.project(a, view), q = camera.project(b, view);
        checkSdl(SDL_RenderLine(renderer, p.x, p.y, q.x, q.y), "Draw metric line");
    };
    auto pathLine = [&](const Ring& ring) {
        for (size_t i = 1; i < ring.size(); ++i) {
            line(ring[i - 1], ring[i]);
        }
    };
    auto rect = [&](WorldPoint a, WorldPoint b) {
        line(a, {b.x, a.y});
        line({b.x, a.y}, b);
        line(b, {a.x, b.y});
        line({a.x, b.y}, a);
    };
    auto mark = [&](WorldPoint p) {
        const double r = 5 * scale / camera.pixelsPerMeter(view);
        line({p.x - r, p.y}, {p.x + r, p.y});
        line({p.x, p.y - r}, {p.x, p.y + r});
    };
    const auto lo = camera.unproject({0, 0}, view),
               hi = camera.unproject({double(view.pixelWidth), double(view.pixelHeight)}, view);
    // Choose a metric grid decade that stays legible at any fit or zoom, including imported levels.
    const auto grid = std::pow(10., std::ceil(std::log10(36 * scale / camera.pixelsPerMeter(view))));
    color(renderer, {37, 49, 55, 255});
    gridScale = {};
    if (showGrid) {
        // Lines at whole multiples of the step, so that their values print exactly.
        for (auto k = std::ceil(lo.x / grid); k * grid <= hi.x; ++k) {
            line({k * grid, lo.y}, {k * grid, hi.y});
            gridScale.columns.emplace_back(k * grid, camera.project({k * grid, 0}, view).x);
        }
        for (auto k = std::ceil(lo.y / grid); k * grid <= hi.y; ++k) {
            line({lo.x, k * grid}, {hi.x, k * grid});
            gridScale.rows.emplace_back(k * grid, camera.project({0, k * grid}, view).y);
        }
        // The axes through the origin, three pixels wide and brighter, so that the origin stands out.
        const auto zero = camera.project({0, 0}, view);
        const float half = 1.5f * scale;
        const SDL_FRect xAxis{0, float(zero.y) - half, float(view.pixelWidth), 2 * half},
            yAxis{float(zero.x) - half, 0, 2 * half, float(view.pixelHeight)};
        color(renderer, {88, 118, 130, 255});
        checkSdl(SDL_RenderFillRect(renderer, &xAxis), "Draw the x axis");
        checkSdl(SDL_RenderFillRect(renderer, &yAxis), "Draw the y axis");
        gridScale.step = grid;
        gridScale.origin = zero;
    }
    const auto& doc = session.document();
    const auto& islands = session.islands();
    auto* painter = graphics.materialRenderer();
    // With the material renderer the rock is drawn in its pass, so that the sun and the lamps light it too.
    const bool lit = materialShown(graphics);
    // Tunnels that leave the rock whole lie behind it: in the renderer's pass too, but during a gesture on
    // the terrain, whose quick preview is drawn here and has to cover them.
    hiddenPainted = lit && !(terrainDraft && previewTerrain);
    drawBuildings(renderer, camera, view, true);
    drawTerrain(renderer, camera, view, lit); // the rock first: structures stand in front of it
    if (lit) {
        drawEarthworks(camera, view); // the rock in front of the rooms where they are dug in
        if (sceneRevision != session.currentRevision() || sectionScene != section) {
            prkos::paint::prepareLevelScene(scene, doc, islands);
            if (section) {
                std::erase_if(scene, [](const auto& instance) { return instance.rearEnvelope; });
            }
            sectionScene = section;
            paintedRevision.reset();
            sceneRevision = session.currentRevision();
        }
        // Rooms follow the level's view, and are lit by its sun as the rock is, inside only by the light
        // their openings let in.
        appearance.perspective = visibleView();
        light = daylight.update(islands, session.terrain().get(), appearance.perspective);
        const auto rock = backdrop();
        const PaintedBuildings shown{rock.buildings, rock.buildingsBehind, rock.buildingMaterial,
                                     rock.settling};
        const bool reuse = paintedRevision == sceneRevision && paintedAppearance == appearance &&
                           paintedLight == light && lastCamera.center == camera.center &&
                           lastCamera.zoom == camera.zoom && paintedWidth == view.pixelWidth &&
                           paintedHeight == view.pixelHeight && !painter->hasReadyMaps() &&
                           rockUploads == 0 && paintedRock && paintedBuildings == shown;
        if (reuse) {
            // Overlay selection, handles and drag previews only need the previously shaded scene.
            if (renderStats.visible || paintedRockTiles || paintedBuildings.front ||
                paintedBuildings.behind) {
                painter->compositeCached();
            }
            // Counters describe this overlay frame; do not attribute previous uploads or waits to it.
            const auto previous = renderStats;
            renderStats = {};
            renderStats.visible = previous.visible;
            renderStats.pending = previous.pending;
            renderStats.meshBytes = previous.meshBytes;
            renderStats.textureBytes = previous.textureBytes;
            renderStats.targetBytes = previous.targetBytes;
            renderStats.indexBytes = previous.indexBytes;
        } else {
            renderStats = painter->draw(scene, camera, view, appearance, false, rock);
            paintedRock =
                (!terrainPrepared || terrainLayer->complete()) && (!earthPrepared || earthLayer->complete());
            paintedRockTiles = !rock.behind.empty() || !rock.front.empty();
            paintedBuildings = shown;
            paintedAppearance = appearance;
            paintedLight = light;
            paintedWidth = view.pixelWidth;
            paintedHeight = view.pixelHeight;
        }
    } else if (painter) {
        // Unsupported retained asset versions are still editable without presenting another set as theirs.
        scene.clear();
        sceneRevision.reset();
        renderStats = painter->draw({}, camera, view, appearance);
        painter = nullptr;
    }
    buildingsPainted = lit; // in the material renderer's pass, set into the rock
    drawBuildings(renderer, camera, view, false);
    buildingsPainted = false;
    if (lampOn) {
        // The lamp: a small star where it hangs.
        const auto at = camera.project(lamp.position, view);
        color(renderer, {255, 214, 150, 255});
        for (int k = 0; k < 4; ++k) {
            const double a = k * std::numbers::pi / 4, x = 7 * std::cos(a), y = 7 * std::sin(a);
            checkSdl(
                SDL_RenderLine(renderer, float(at.x - x), float(at.y - y), float(at.x + x), float(at.y + y)),
                "Draw the lamp");
        }
    }
    for (const auto& [id, assembly] : islands.assemblies()) {
        const auto& world = *assembly.world;
        color(renderer, {110, 140, 142, 255});
        if (!painter) {
            fillSilhouette(renderer, world.contours, camera, view);
        }
        if (overlays && why &&
            std::any_of(world.decisions.begin(), world.decisions.end(),
                        [&](const auto& decision) { return decision.pathId == selected; })) {
            color(renderer, {150, 174, 182, 255});
            for (const auto& edge : world.graph.edges) {
                pathLine(edge.points);
            }
            const auto decision =
                std::ranges::find(world.decisions, selected, &prkos::organic::Decision::pathId);
            color(renderer, {255, 191, 83, 255});
            for (const auto& socket : assembly.input.sockets) {
                if (socket.path == selected &&
                    std::ranges::find(decision->anchors, socket.root.id) != decision->anchors.end()) {
                    mark(socket.root.position);
                }
            }
        }

        for (size_t i = 0; i < world.decisions.size(); ++i) {
            const auto& d = world.decisions[i];
            const auto& path = world.gameplay[i];
            color(renderer,
                  d.rejection.empty() ? SDL_Color{143, 236, 181, 255} : SDL_Color{255, 147, 121, 255});
            if (overlays || !d.rejection.empty()) {
                pathLine(path.points);
            }
            if (!d.rejection.empty()) {
                auto at = camera.project(path.points.front(), view);
                if (at.x >= 0 && at.x < view.pixelWidth && at.y >= 0 && at.y < view.pixelHeight) {
                    rejectionLabels.emplace_back(at, reasonText(d.rejection));
                }
            }
        }
    }
    if (measureScale && selected.empty()) {
        // Seat the scale figure on the nearest visible, supported tread.
        double best = std::numeric_limits<double>::infinity();
        WorldPoint contact{};
        const bool inspectingRoom =
            std::ranges::any_of(doc.regions, [](const auto& region) { return region.envelope.has_value(); });
        auto clearHead = [&](double x, double foot) {
            if (!inspectingRoom) {
                return true;
            }
            for (const auto& [key, site] : islands.architectureSites()) {
                for (const auto& house : site.plan->buildings) {
                    for (const auto& piece : house.shell) {
                        if (!piece.properties.physical) {
                            continue;
                        }
                        for (double height : {.08, .85, 1.72}) {
                            if (prkos::insidePolygon({x, foot - height}, piece.outline)) {
                                return false;
                            }
                        }
                    }
                }
            }
            return true;
        };
        auto candidate = [&](const Ring& profile, double penalty = 0.) {
            for (size_t i = 1; i < profile.size(); ++i) {
                const auto a = profile[i - 1], b = profile[i];
                if (b.x <= a.x || a.x > hi.x || b.x < lo.x) {
                    continue;
                }
                const double margin = inspectingRoom ? std::min(.18, .5 * (b.x - a.x)) : 0.;
                const double x = std::clamp(camera.center.x, a.x + margin, b.x - margin);
                const double y = std::lerp(a.y, b.y, (x - a.x) / (b.x - a.x));
                const double score = penalty + std::hypot(2 * (camera.center.x - x), camera.center.y - y);
                if (y - 1.75 >= lo.y && y <= hi.y && score < best && clearHead(x, y)) {
                    best = score;
                    contact = {x, y};
                }
            }
        };
        for (const auto& [id, island] : islands.assemblies()) {
            for (size_t i = 0; i < island.world->gameplay.size(); ++i) {
                if (island.world->decisions[i].rejection.empty()) {
                    candidate(island.world->gameplay[i].points);
                }
            }
        }
        for (const auto& [key, site] : islands.architectureSites()) {
            for (const auto& building : site.plan->buildings) {
                for (const auto& piece : building.shell) {
                    if (piece.properties.traversable) {
                        candidate(piece.walk, piece.role == prkos::architecture::RoomRole::Roof ? 2.3 : 0.);
                    }
                }
            }
        }
        if (std::isfinite(best)) {
            drawScaleProxy(renderer, camera, view, contact);
        }
    }
    if (overlays) {
        color(renderer, {232, 191, 102, 255});
        for (const auto& a : doc.authored.anchors) {
            const bool current = a.id == selected || group.contains(a.id);
            color(renderer, current ? SDL_Color{255, 226, 159, 255} : SDL_Color{232, 191, 102, 255});
            auto position = a.position;
            if (current && dragging) {
                position.x += pointer.x - origin.x;
                position.y += pointer.y - origin.y;
            }
            mark(position);
        }
        for (const auto& a : doc.moduleMounts()) {
            mark(a.position);
        }
        for (const auto& bed : doc.beds) {
            line({bed.left, bed.top}, {bed.right, bed.top});
        }
        color(renderer, {194, 138, 219, 255});
        for (const auto& r : doc.authored.reservations) {
            const bool current = r.id == selected || group.contains(r.id);
            const auto dx = current && dragging ? pointer.x - origin.x : 0,
                       dy = current && dragging ? pointer.y - origin.y : 0;
            color(renderer, current ? SDL_Color{255, 226, 159, 255} : SDL_Color{194, 138, 219, 255});
            rect({r.bounds.left + dx, r.bounds.top + dy}, {r.bounds.right + dx, r.bounds.bottom + dy});
        }
    }
    drawBuildingGuides(renderer, camera, view, scale);
    auto highlightOpening = [&](const prkos::architecture::RoomOpening& opening) {
        color(renderer, opening.window ? SDL_Color{95, 198, 251, 255} : SDL_Color{72, 255, 158, 255});
        line(opening.a, opening.b);
        mark(opening.a);
        mark(opening.b);
    };
    if (!dragging && kind == Kind::Region && inspector) {
        color(renderer, {255, 211, 91, 255});
        for (const auto& [key, site] : islands.architectureSites()) {
            for (const auto& room : site.plan->buildings) {
                if (room.owner != selected) {
                    continue;
                }
                if (roomBoundary == "rear") {
                    for (const auto& piece : room.shell) {
                        if (piece.role == prkos::architecture::RoomRole::Back && !piece.outline.empty()) {
                            pathLine(piece.outline);
                            line(piece.outline.back(), piece.outline.front());
                            rejectionLabels.emplace_back(camera.project(piece.outline.front(), view),
                                                         prkos::idText(selected) + " rear");
                        }
                    }
                }
                const auto edge = room.profiles.find(roomBoundary);
                if (edge != room.profiles.end()) {
                    pathLine(edge->second);
                    rejectionLabels.emplace_back(camera.project(edge->second.front(), view),
                                                 prkos::idText(selected) + " " + roomBoundary);
                }
            }
        }
        const auto room = std::ranges::find(doc.regions, selected, &prkos::architecture::Region::id);
        if (room != doc.regions.end() && room->envelope) {
            const auto evidence = inspectBoundary(doc, islands, *room, roomBoundary, false);
            for (const auto& opening : evidence.openings) {
                highlightOpening(opening);
            }
        }
    }
    if (kind == Kind::Tunnel && inspector) {
        color(renderer, {255, 211, 91, 255});
        for (const auto& [key, site] : islands.architectureSites()) {
            for (const auto& building : site.plan->buildings) {
                if (building.owner != selected) {
                    continue;
                }
                for (const auto& piece : building.shell) {
                    if (piece.boundary == "rear") {
                        pathLine(piece.outline);
                        line(piece.outline.back(), piece.outline.front());
                    }
                }
            }
        }
    }
    // The selected room's control points, and its outline while a slider or a point moves.
    if (const auto overlay = shapeOverlay()) {
        const double r = 4 * scale / camera.pixelsPerMeter(view);
        if (shapePreview) {
            color(renderer, {120, 226, 255, 255});
            pathLine(overlay->outline.left);
            pathLine(overlay->outline.roof);
            pathLine(overlay->outline.right);
        }
        for (size_t i = 0; i < overlay->handles.size(); ++i) {
            const auto p = overlay->handles[i];
            color(renderer, shapeHandle == i     ? SDL_Color{255, 255, 255, 255}
                            : overlay->smooth[i] ? SDL_Color{120, 226, 255, 255}
                                                 : SDL_Color{255, 160, 90, 255});
            if (overlay->smooth[i]) {
                line({p.x - r, p.y}, {p.x, p.y - r});
                line({p.x, p.y - r}, {p.x + r, p.y});
                line({p.x + r, p.y}, {p.x, p.y + r});
                line({p.x, p.y + r}, {p.x - r, p.y});
            } else {
                rect({p.x - r, p.y - r}, {p.x + r, p.y + r});
            }
        }
    }
    if (dragging && placementBounds) {
        const auto b = *placementBounds;
        color(renderer, {100, 210, 247, 255});
        if (snapX) {
            line({*snapX, b.top - .3}, {*snapX, b.bottom + .3});
        }
        if (snapY) {
            line({b.left - .3, *snapY}, {b.right + .3, *snapY});
        }
        for (const auto& opening : placementOpenings) {
            highlightOpening(opening);
        }
    }
    if ((tool == Tool::Reserve || tool == Tool::Region) && dragging) {
        rect(origin, pointer);
    }
    for (const auto& path : doc.authored.paths) {
        if (path.id == selected || group.contains(path.id)) {
            color(renderer, {255, 221, 150, 255});
            auto points = path.points;
            if (group.size() > 1 && dragging) {
                for (auto& point : points) {
                    point.x += pointer.x - origin.x;
                    point.y += pointer.y - origin.y;
                }
            }
            const auto it = doc.settings.find(path.id);
            const double radius = it == doc.settings.end() ? 0 : it->second.roundingM;
            pathLine(prkos::roundedSurface(points, path.id == selected && roundingPreview ? *roundingPreview
                                                                                          : radius));
            for (auto q : points) {
                mark(q);
            }
        }
    }
    if (inspector && surveyVisible) {
        refreshSurvey();
        if (surveyLayer == 0) {
            color(renderer, {128, 194, 201, 255});
            for (const auto& region : survey.spaces) {
                if (!measuredKey.empty() && measuredKey != region.key) {
                    continue;
                }
                for (const auto& cell : region.cells) {
                    line(cell[0], cell[1]);
                    line(cell[2], cell[3]);
                }
                const auto& first = region.cells.front();
                const auto& last = region.cells.back();
                line(first[0], first[3]);
                line(last[1], last[2]);
            }
        } else if (surveyLayer == 1) {
            color(renderer, {233, 185, 98, 255});
            for (const auto& face : survey.faces) {
                line(face.a, face.b);
                const WorldPoint mid{(face.a.x + face.b.x) / 2, (face.a.y + face.b.y) / 2};
                line(mid, {mid.x + .25 * face.normal.x, mid.y + .25 * face.normal.y});
            }
        } else if (surveyLayer >= 3) {
            if (surveyLayer == 3) {
                color(renderer, {172, 144, 109, 255});
                for (const auto& volume : survey.spaces) {
                    for (const auto& cell : volume.cells) {
                        if (auto boundary = volume.treadClearance(cell)) {
                            for (size_t i = 0; i < boundary->size(); ++i) {
                                line((*boundary)[i], (*boundary)[(i + 1) % boundary->size()]);
                            }
                        }
                    }
                }
            }
            if (surveyLayer == 4) {
                color(renderer, {133, 225, 172, 255});
                for (const auto& transition : survey.transitions) {
                    for (const auto& segment : transition.openings) {
                        line(segment[0], segment[1]);
                    }
                }
            }
            color(renderer, {225, 158, 123, 255});
            if (surveyLayer == 3) {
                for (const auto& envelope : survey.zones) {
                    rect({envelope.bounds.left, envelope.bounds.top},
                         {envelope.bounds.right, envelope.bounds.bottom});
                }
            }
        } else if (surveyLayer == 2) {
            color(renderer, {140, 223, 121, 255});
            for (const auto& site : survey.growth) {
                rect({site.bounds.left, site.bounds.top}, {site.bounds.right, site.bounds.bottom});
            }
        }
    }
    if (measureScale && !selected.empty()) {
        if (const auto* profile = session.walkProfile(selected)) {
            const double x = std::clamp(pointer.x, profile->front().x, profile->back().x);
            if (auto y = prkos::sampleSurface(*profile, x)) {
                drawScaleProxy(renderer, camera, view, {x, *y});
            }
        }
    }
    color(renderer, {160, 216, 248, 255});
    if (tool == Tool::Select && dragging) {
        pathLine(preview());
    }
    if (tool == Tool::Surface && !draft.empty()) {
        pathLine(draft);
        line(draft.back(), pointer);
        for (auto q : draft) {
            mark(q);
        }
    }
    drawTerrainGuides(renderer, camera, view, scale);
    drawContactGuides(renderer, camera, view);
}
} // namespace foundry
