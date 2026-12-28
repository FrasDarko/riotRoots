#include "levelEditor.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
namespace foundry {
namespace {
using prkos::WorldPoint;
} // namespace
std::string LevelEditor::openedMessage() const {
    const auto& doc = session.document();
    std::string text = "Opened " + file.filename().string();
    if (!doc.retainedFields().empty()) {
        text += "  |  See preserved fields in the inspector";
    }
    return text;
}
LevelEditor::LevelEditor(const char* filename, SDL_Window* window, Graphics& graphics)
    : osWindow(window), ui(window, graphics.drawTarget()) {
    if (filename) {
        file = filename;
        session.replace(prkos::LevelDocument::load(file));
        message = openedMessage();
        const auto& doc = session.document();
        // A level that is only rock, or only buildings, so far: start where the work is.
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
void LevelEditor::cancelGesture() {
    markingClearing = false;
    clearingStart.reset();
    dirtyCanvas |= dragging || curveDrag || trail || terrainDraft || roomDraft || openingDraft ||
                   windowDraft || tunnelDraft || tunnelPreview || platformDraft || platformPreview ||
                   lampDraft || hangPlace;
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
    lampGrab = false;
    lampWish.reset();
    lampDraft.reset();
    hangPlace.reset();
    draftCast = {};
    // A terrain gesture or slider in progress is dropped with its preview; nothing was committed yet.
    curveDrag.reset();
    trail.reset();
    if (terrainDraft) {
        dropTerrainDraft();
    }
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
void LevelEditor::selectAt(WorldPoint point, double tolerance) {
    chosenOpening.reset();
    chosenWindow.reset();
    tunnelPoint.reset();
    platformPoint.reset();
    lampPart.reset();
    lampRefusal.reset();
    const auto previous = std::move(selected);
    selected.clear();
    resizeEdges = 0;
    kind = Kind::None;
    dirtyCanvas = true;
    origin = point;
    // A lamp before the room it hangs in; to gather a group its room is meant, with which it moves.
    if (!ImGui::GetIO().KeyCtrl && pickLamp(point, tolerance, previous)) {
        return;
    }
    // A tunnel's line and handles and a platform's top before the rooms and openings they reach; a
    // tunnel's clear space and a platform's slab after them.
    if (!pickBuildingTunnel(point, tolerance, previous, false) &&
        !pickBuildingPlatform(point, tolerance, previous, false) &&
        !pickBuildingRoom(point, tolerance, previous) &&
        !pickBuildingTunnel(point, tolerance, previous, true)) {
        pickBuildingPlatform(point, tolerance, previous, true);
    }
}
void LevelEditor::accept(prkos::Camera& camera, Graphics& graphics) {
    if (prompt == Prompt::Open) {
        session.replace(prkos::LevelDocument::load(input));
        file = input;
        selected.clear();
        fit(camera, canvasView);
        message = openedMessage();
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
        appearance.lamps.push_back(pointerLamp);
    }
    dirtyCanvas = true;
}
void LevelEditor::action(SDL_Keycode key, prkos::Camera& camera, bool saveAs) try {
    settleTerrain(); // a terrain edit still generating applies before any command
    if (!materialAvailable && (key == SDLK_M || key == SDLK_H || key == SDLK_K)) {
        message = "Material inspection requires GPU paint.";
        return;
    }
    editStart = SDL_GetTicksNS();
    lampRefusal.reset();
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
        message = overlays ? "Guides visible" : "Guides hidden";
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
    if (key != SDLK_TAB && key != SDLK_F1 && key != SDLK_HOME && key != SDLK_F) {
        cancelGesture();
    }
    if (key != SDLK_N && key != SDLK_O) {
        confirmation.clear();
    }
    if (key == SDLK_DELETE && group.size() > 1) {
        message = "Select a single element to delete.";
        return;
    }
    if (key == SDLK_N || key == SDLK_O || key == SDLK_Z || key == SDLK_Y || key == SDLK_DELETE ||
        key == SDLK_B) {
        group.clear();
    }
    switch (key) {
    case SDLK_V:
        tool = Tool::Select;
        message = "Click to select.";
        break;
    case SDLK_B:
        // Pressed again, the Building tool goes on to its next mode: rooms, openings, tunnels, platforms,
        // lamps.
        chooseBuildingMode(tool != Tool::Building                   ? buildingMode
                           : buildingMode == BuildingMode::Room     ? BuildingMode::Opening
                           : buildingMode == BuildingMode::Opening  ? BuildingMode::Tunnel
                           : buildingMode == BuildingMode::Tunnel   ? BuildingMode::Platform
                           : buildingMode == BuildingMode::Platform ? BuildingMode::Lamp
                                                                    : BuildingMode::Room);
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
        if (kind == Kind::BuildingLamp) {
            deleteLamp();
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
    if (editName && trace) {
        SDL_Log("edit=%s document_ms=%.4f visualization_ms=%.4f total_ms=%.4f", editName,
                session.documentMs(), frameMs, double(SDL_GetTicksNS() - editStart) / 1e6);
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
                                prkos::paint::Detail fineness, bool diagnostics) {
    appearance = look;
    detail = fineness;
    camera.zoom = 1.;
    camera.zoom = view.pixelWidth / (widthM * camera.pixelsPerMeter(view));
    overlays = diagnostics;
    showGrid = false;
    updateTerrain(graphics);
    updateVegetation(graphics);
    drawCanvas(graphics, camera, view, 1.f);
    if (trace) {
        SDL_Log("capture draws=%zu vertices=%zu mesh_bytes=%zu texture_bytes=%zu frame_ms=%.4f",
                renderStats.draws, renderStats.vertices, renderStats.meshBytes, renderStats.textureBytes,
                renderStats.frameMs);
    }
}
void LevelEditor::drawCanvas(Graphics& graphics, const prkos::Camera& camera, const prkos::Viewport& view,
                             float scale) {
    auto* renderer = graphics.drawTarget();
    color(renderer, {18, 27, 33, 255});
    checkSdl(SDL_RenderClear(renderer), "Clear canvas");
    canvasNotes.clear();
    const auto lo = camera.unproject({0, 0}, view),
               hi = camera.unproject({double(view.pixelWidth), double(view.pixelHeight)}, view);
    gridScale = {};
    if (showGrid) {
        // Lines at whole multiples of each axis's divisions from the origin, so that their values print
        // exactly. Zoom leaves lines out; it never moves one.
        const double px = camera.pixelsPerMeter(view);
        const auto zero = camera.project(grid.origin, view);
        const auto lay = [&](const GridAxis& axis, double from, double low, double high, double zeroPixel) {
            GridScale::Axis out;
            out.lines = rulerLines(axis, profile.get(), px, 36 * scale, 9 * scale);
            out.zero = zeroPixel;
            for (auto* lines : {&out.minor, &out.major}) {
                const double units = lines == &out.minor ? out.lines.minor : out.lines.major;
                const double step = units * out.lines.unitM;
                for (auto k = std::ceil((low - from) / step); units > 0 && from + k * step <= high; ++k) {
                    lines->emplace_back(k * units, zeroPixel + k * step * px);
                }
            }
            return out;
        };
        gridScale.x = lay(grid.x, grid.origin.x, lo.x, hi.x, zero.x);
        gridScale.y = lay(grid.y, grid.origin.y, lo.y, hi.y, zero.y);
        gridScale.shown = true;
        const float wide = float(view.pixelWidth), high = float(view.pixelHeight);
        for (const bool strong : {false, true}) {
            color(renderer, strong ? SDL_Color{37, 49, 55, 255} : SDL_Color{27, 37, 43, 255});
            for (const auto& [units, x] : strong ? gridScale.x.major : gridScale.x.minor) {
                checkSdl(SDL_RenderLine(renderer, float(x), 0, float(x), high), "Draw a grid line");
            }
            for (const auto& [units, y] : strong ? gridScale.y.major : gridScale.y.minor) {
                checkSdl(SDL_RenderLine(renderer, 0, float(y), wide, float(y)), "Draw a grid line");
            }
        }
        // The axes through the origin, three pixels wide and brighter, so that the origin stands out; a local
        // one in another colour.
        const float half = 1.5f * scale;
        const SDL_FRect xAxis{0, float(zero.y) - half, wide, 2 * half},
            yAxis{float(zero.x) - half, 0, 2 * half, high};
        color(renderer, grid.local() ? SDL_Color{160, 124, 68, 255} : SDL_Color{88, 118, 130, 255});
        checkSdl(SDL_RenderFillRect(renderer, &xAxis), "Draw the x axis");
        checkSdl(SDL_RenderFillRect(renderer, &yAxis), "Draw the y axis");
    }
    auto* painter = graphics.materialRenderer();
    // With the material renderer the rock is drawn in its pass, so that the sun and the lamps light it too.
    const bool lit = materialShown(graphics);
    // Tunnels that leave the rock whole lie behind it: in the renderer's pass too, but during a gesture on
    // the terrain, whose quick preview is drawn here and has to cover them.
    hiddenPainted = lit && !(terrainDraft && previewTerrain);
    drawBuildings(renderer, camera, view, true);
    drawTerrain(renderer, camera, view, lit); // the rock first: buildings stand in front of it
    if (lit) {
        // Buildings follow the level's view and are lit by its sun as the rock is.
        appearance.perspective = visibleView();
        light = daylight.update(session.terrain());
        if (hungLamps.revision != session.currentRevision() || hungLamps.mesh != meshKey) {
            auto lamps = shownFixtures();
            const bool grey = lampView == prkos::paint::FittingView::OneStuff;
            if (grey) {
                for (auto& fixture : lamps) {
                    fixture.metal = {.colour = {0xb4, 0xb4, 0xb4}, .metallic = 0, .roughness = .8};
                    fixture.light = {.on = true, .power = 1, .colour = {0xff, 0xff, 0xff}, .strength = 1};
                }
            }
            auto looks = prkos::paint::fixtureLooks(lamps);
            const bool same = looks && hungLamps.looks && *looks == *hungLamps.looks;
            hungLamps = {session.currentRevision(), meshKey,
                         prkos::paint::fixtureLamps(lamps, visibleView(), shownLamps()),
                         same ? hungLamps.looks : std::move(looks)};
            if (grey) { // lit from the front, from the upper left, as a model is: its shape is what matters
                for (auto& each : hungLamps.lights) {
                    each.position.x -= 1.2;
                    each.position.y -= .6;
                    each.depthM = std::max(0., each.depthM - 1.6);
                    each.bodyM = 0;
                }
            }
        }
        auto shownLook = appearance; // with the light of the level's own lamps beside that at the pointer
        shownLook.lamps.insert(shownLook.lamps.end(), hungLamps.lights.begin(), hungLamps.lights.end());
        const auto rock = backdrop();
        const PaintedBuildings shown{rock.buildings, rock.buildingsBehind, rock.buildingMaterial,
                                     rock.settling, rock.fixtures};
        const bool reuse = paintedRevision == session.currentRevision() && paintedAppearance == shownLook &&
                           paintedLight == light && lastCamera.center == camera.center &&
                           lastCamera.zoom == camera.zoom && paintedWidth == view.pixelWidth &&
                           paintedHeight == view.pixelHeight && rockUploads == 0 && paintedRock &&
                           paintedBuildings == shown;
        if (reuse) {
            // Overlay selection, handles and drag previews only need the previously shaded scene.
            if (paintedRockTiles || paintedBuildings.front || paintedBuildings.behind) {
                painter->compositeCached();
            }
            // Counters describe this overlay frame; do not attribute previous uploads or waits to it.
            const auto previous = renderStats;
            renderStats = {};
            renderStats.meshBytes = previous.meshBytes;
            renderStats.textureBytes = previous.textureBytes;
            renderStats.targetBytes = previous.targetBytes;
        } else {
            renderStats = painter->draw(camera, view, shownLook, false, rock);
            paintedRock = !terrainPrepared || terrainLayer->complete();
            paintedRockTiles = !rock.rock.empty();
            paintedBuildings = shown;
            paintedAppearance = std::move(shownLook);
            paintedLight = light;
            paintedWidth = view.pixelWidth;
            paintedHeight = view.pixelHeight;
        }
    }
    buildingsPainted = lit; // in the material renderer's pass, set into the rock
    drawBuildings(renderer, camera, view, false);
    buildingsPainted = false;
    drawVegetation(graphics, camera, view);
    if (lampOn) {
        // The lamp: a small star where it hangs.
        const auto at = camera.project(pointerLamp.position, view);
        color(renderer, {255, 214, 150, 255});
        for (int k = 0; k < 4; ++k) {
            const double a = k * std::numbers::pi / 4, x = 7 * std::cos(a), y = 7 * std::sin(a);
            checkSdl(
                SDL_RenderLine(renderer, float(at.x - x), float(at.y - y), float(at.x + x), float(at.y + y)),
                "Draw the lamp");
        }
    }
    drawBuildingGuides(renderer, camera, view, scale);
    drawTerrainGuides(renderer, camera, view, scale);
    drawContactGuides(renderer, camera, view);
}
} // namespace foundry
