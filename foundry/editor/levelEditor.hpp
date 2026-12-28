/// @file
/// @brief Native Foundry workspace for metric authoring, contextual inspection and cached scene composition.
#pragma once
#include "editing/contactWorker.hpp"
#include "editing/editSession.hpp"
#include "editing/gridSettings.hpp"
#include "editing/lampEditing.hpp"
#include "editing/loadedProfile.hpp"
#include "editing/platformEditing.hpp"
#include "editing/playgroundDraft.hpp"
#include "editing/terrainCurves.hpp"
#include "editing/terrainPreview.hpp"
#include "editing/tunnelEditing.hpp"
#include "graphics/graphics.hpp"
#include "prkos/level/levelDaylight.hpp"
#include "prkos/procgen/buildings/extrusion.hpp"
#include "prkos/render/buildingVertices.hpp"
#include "prkos/render/terrainLayer.hpp"
#include "prkos/runtime/levelLamps.hpp"
#include "prkos/runtime/vegetationScene.hpp"
#include "toolkit/fileDialog.hpp"
#include "toolkit/grassPlan.hpp"
#include "toolkit/uiContext.hpp"
#include "view/canvasDrawing.hpp"
#include <future>
#include <imgui.h>
#include <span>
namespace foundry {
/// @brief Coordinates one window's authored session, transient gestures and disposable canvas texture.
/// @details The borrowed window and Graphics must outlive the editor. All calls use the video thread.
class LevelEditor {
public:
    /// @brief Open a validated level or begin an empty document using the current SDL compositor.
    LevelEditor(const char* filename, SDL_Window* window, Graphics& graphics);
    /// @brief Propose this file as the movement profile, and read it if it is there.
    void startWithProfile(const std::filesystem::path& path);
    /// @brief Queue platform input. Return false only when the window close should proceed.
    bool event(const SDL_Event& event);
    /// @brief Compose the editor. Scene repaint is limited to changed camera, scene or gesture data.
    void draw(Graphics& graphics, prkos::Camera& camera, const prkos::Viewport& windowView,
              float displayScale);
    /// @brief Render a clean gallery frame using the same canvas, culling and published meshes as editing.
    /// @param widthM Horizontal world extent around the camera centre, in metres.
    /// @param look Capture lighting and material inspection channel, applied before drawing.
    /// @param fineness How finely the rock is painted.
    void captureCanvas(Graphics& graphics, prkos::Camera& camera, const prkos::Viewport& view, double widthM,
                       bool trace, const prkos::paint::Appearance& look, prkos::paint::Detail fineness,
                       bool diagnostics);
    /// @return True after the user confirms a pending window close.
    bool closing() const {
        return closeApproved;
    }
    /// @return Whether background work (terrain tiles, a terrain preview, the traces of buildings) will still
    /// change the picture: the caller keeps drawing instead of waiting for input.
    bool busy() const;
    /// @brief Record edit-to-presentation latency from monotonic SDL ticks.
    void presented(double frameMs, bool trace);
    /// What the buildings leave where they meet the rock (prkos/procgen/terrainContact).
    enum class ContactView {
        Off,   ///< Nothing: the rock and the buildings as they were made.
        On,    ///< Shown, as in the game.
        Joints ///< For development: also the joints by kind, their normals, the distance and what is guarded.
    };
    /// @brief Choose what is shown. It never changes the level; On by default.
    void showContacts(ContactView view);
    /// @brief Toggle the local preview. Always starts hidden, including levels planted for play.
    void showVegetation(bool on);
    void showGrassEditor() {
        patchesOpen = true;
        showVegetation(true);
    }
    /// @return Whether vegetation is requested for this window.
    bool vegetationShown() const {
        return plantsShown;
    }
    /// @return Reason the requested field could not be prepared, for unattended captures.
    const std::string& vegetationError() const {
        return plantError;
    }

private:
    enum class Tool { Select, Terrain, Building };
    enum class Kind { None, BuildingRoom, BuildingTunnel, BuildingPlatform, BuildingLamp };
    /// What the Building tool draws: rooms (and their openings, by a double click), openings, tunnels,
    /// platforms or lamps.
    enum class BuildingMode { Room, Opening, Tunnel, Platform, Lamp };
    enum class Prompt { None, Open, Save, Image };
    SDL_Window* osWindow; ///< Borrowed.
    toolkit::UiContext ui;
    EditSession session;
    bool plantsShown = false, plantsAnimating = false;
    std::optional<prkos::paint::VegetationScene> plants;
    std::future<prkos::paint::VegetationScene> planting;
    std::unique_ptr<prkos::paint::VegetationRenderer> plantRenderer;
    std::optional<std::uint64_t> plantRevision;
    std::filesystem::path plantFile;
    std::string plantError, plantNotice;
    prkos::LevelVegetation plantDraft;
    struct GrassEdit {
        std::optional<std::uint64_t> revision;
        std::filesystem::path level;
        std::vector<prkos::Path> walks;
        prkos::grass::Patch patch;
        toolkit::GrassPlan plan;
        std::string style, error;
        int selected = 0;
        bool reload = true, dirty = false;
    } grassEdit;
    bool patchesOpen = false;
    void grassWindow();
    bool markingClearing = false;
    std::optional<prkos::WorldPoint> clearingStart;
    void clearingInput(const prkos::Camera& camera, prkos::PixelPoint cursor, bool hovered);
    double plantClock = 0;
    void vegetationControls();
    void updateVegetation(Graphics& graphics);
    void drawVegetation(Graphics& graphics, const prkos::Camera& camera, const prkos::Viewport& view);
    Tool tool = Tool::Select;
    Kind kind = Kind::None;
    Prompt prompt = Prompt::None;
    std::filesystem::path file;
    prkos::Id selected;
    std::set<prkos::Id> group;
    unsigned resizeEdges{}; ///< Left, right, top and bottom handle bits for the current metric drag.
    bool roomSnap = true;
    std::optional<double> snapX, snapY;
    /// @brief Snap the pointer of a rectangle gesture to the grid, to the edges of `peers`, and
    /// set snapX and snapY to the lines it snapped to.
    /// @param moved The rectangle being moved or resized (by resizeEdges, from `origin`); none while a
    /// new one is drawn from `origin`.
    /// @param bypass Snap nothing (Alt held); nor does a gesture while the toolbar's Snap is off.
    void snapBoxPointer(prkos::WorldPoint& point, double reach, bool bypass,
                        std::optional<prkos::Bounds> moved, std::span<const prkos::Bounds> peers);
    /// True while a slider that changed the level is still held: its next changes amend the same undo
    /// step, so the level follows the slider live and one undo takes the whole drag back.
    bool amending{};
    bool amendingMaterial{}; ///< The same for the building material's sliders.
    prkos::WorldPoint origin{}, pointer{};
    bool dragging{}, help{}, inspector = true, dirtyCanvas = true, needsFit = true, closeApproved{};
    bool showPrompt{}, showConfirmation{}, focusSelection{};
    std::optional<std::uint64_t> paintedRevision;
    std::string message = "Ready", input, confirmation;
    const char* editName = nullptr;
    Uint64 editStart{};
    bool lampOn{};                                    ///< The lamp follows the pointer over the canvas (K).
    prkos::paint::Lamp pointerLamp{.strength = 1.5f}; ///< The lamp at the pointer, kept while it is off.
    /// Light the view with the lamp while it is on (Appearance::lamps), and draw the canvas again.
    void placeLamp();
    bool showGrid = true;
    bool overlays = true, materialAvailable{};
    prkos::paint::Appearance appearance;
    prkos::paint::Detail detail = prkos::paint::Detail::Full; ///< How finely the rock is painted.
    prkos::paint::RenderStats renderStats;
    // ---- the rulers and the grid (gridPanel.cpp), for this session: no level keeps them
    GridSettings grid;
    LoadedProfile profile; ///< What the rulers' character units and the playground are made to.
    std::string profileInput = "movement-profile.json"; ///< Unless startWithProfile names another.
    toolkit::PathPicker profilePicker;
    bool terrainSnap{};                     ///< The points of terrain lines snap to the grid too.
    std::optional<CurvePoint> pressedPoint; ///< The last point of a terrain line pressed or added.
    prkos::WorldPoint roomPressed{};        ///< Where a room was pressed: its nearest corner is meant.
    /// @return What a drag snaps to now.
    SnapGrid canvasGrid() const {
        return snapGrid(grid, profile.get());
    }
    /// @return The vertex a local origin may be put at: the chosen point of a tunnel, a platform or a terrain
    /// line, or the corner of the selected room nearest to where it was pressed.
    std::optional<prkos::WorldPoint> selectedVertex() const;
    /// @brief The Display tab's section for the rulers and the grid.
    void inspectGrid();
    /// @brief The path of a movement profile, Load and Browse. @return Whether one was read in this frame.
    bool inspectProfile();
    /// @brief Read the profile at `profileInput`; the last valid one stays where it is not valid.
    bool loadProfile();
    // ---- Tools, Generate Playground (playgroundDialog.cpp)
    PlaygroundDraft playground; ///< The dialog's choice, kept for the next time.
    bool showPlayground{};      ///< Open the dialog in the next frame.
    void playgroundDialog(prkos::Camera& camera);
    /// @brief Put the playground in place of the document, after asking about unsaved work. Whatever fails
    /// leaves the document as it is.
    void generatePlayground(prkos::Camera& camera);
    /// The grid of the last drawn canvas, in its drawable pixels, for the values that workspace() writes
    /// along the axes.
    struct GridScale {
        struct Axis {
            RulerLines lines;
            double zero{};                                       ///< Pixel of the origin; may lie outside.
            std::vector<std::pair<double, double>> major, minor; ///< Every line: (units, pixel).
        } x, y;
        bool shown{};
    } gridScale;
    SdlOwner<SDL_Texture, SDL_DestroyTexture> canvas;
    prkos::Viewport canvasView{1, 1, 1, 1};
    prkos::Camera lastCamera{};
    float lastScale{};
    prkos::paint::Appearance paintedAppearance;
    int paintedWidth{}, paintedHeight{};

    double uiMs{}, sceneMs{};
    bool repainted{};
    void cancelGesture();
    void selectAt(prkos::WorldPoint point, double tolerance);
    void action(SDL_Keycode key, prkos::Camera& camera, bool saveAs = false);
    void accept(prkos::Camera& camera, Graphics& graphics);
    /// @return What the status line says of the level just opened.
    std::string openedMessage() const;
    bool confirm(std::string requested);
    void fit(prkos::Camera& camera, const prkos::Viewport& view, bool selectedOnly = false) const;
    void paintCanvas(Graphics& graphics, const prkos::Camera& camera, float scale);
    void drawCanvas(Graphics& graphics, const prkos::Camera& camera, const prkos::Viewport& view,
                    float scale);
    void workspace(Graphics& graphics, prkos::Camera& camera, const prkos::Viewport& view, float scale);
    /// @brief Write the grid's values, with metres beside other units, along the axes of the canvas at `pos`.
    void gridLabels(ImVec2 pos, float width, float height) const;
    void canvasInput(prkos::Camera& camera, prkos::PixelPoint cursor, float scale, bool hovered);
    void inspect(prkos::Camera& camera);
    void dialogs(prkos::Camera& camera, Graphics& graphics);
    void shortcuts(prkos::Camera& camera, bool canvasHovered);

    // ---- navigation (navigation.cpp): the camera controls and the minimap of the terrain prototype
    /// A pan in progress: which button started it, how far it has moved (drawable pixels) and the
    /// world point of a left press on empty space, which becomes a click when the pointer barely moves.
    struct PanGesture {
        int button{}; ///< ImGuiMouseButton
        double moved{};
        std::optional<prkos::WorldPoint> click;
    };
    std::optional<PanGesture> pan;
    std::optional<PanGesture> panClick; ///< A pan released without moving: a click for the tool.
    /// @return Whether a pan, wheel zoom or horizontal scroll consumed this frame's pointer input.
    bool navigate(prkos::Camera& camera, prkos::PixelPoint cursor, bool hovered);
    /// @brief Begin a pan with the left button on empty space; a release without movement is a click.
    void panFromClick(prkos::WorldPoint point);
    /// @return Everything worth showing, in metres: the terrain's extent and the buildings.
    std::optional<prkos::Bounds> extent(bool selectedOnly = false) const;
    /// @brief Keep the zoom between "the level at half its fitted size" and 8, and the view on the level.
    void clampCamera(prkos::Camera& camera, const prkos::Viewport& view) const;
    double minimumZoom(const prkos::Viewport& view) const;
    /// @brief Zoom by wheel steps around the centre of the canvas.
    void zoomCentre(prkos::Camera& camera, double steps) const;
    /// @brief One drawable pixel per generator unit (24 px/m), like the prototype's 1:1.
    void actualSize(prkos::Camera& camera) const;
    /// @brief Draw the level overview in a corner of the canvas; click or drag in it to move the view.
    /// @return Whether the pointer is over the overview (the canvas below then ignores it).
    bool minimap(Graphics& graphics, prkos::Camera& camera, float left, float top, float width, float height);
    SdlOwner<SDL_Texture, SDL_DestroyTexture> minimapTexture;
    std::optional<std::uint64_t> minimapRevision;
    const prkos::LevelTerrain* minimapTerrain{};
    prkos::Bounds minimapBounds{};
    bool minimapDrag{}, showMinimap = true;

    // ---- terrain (terrainTool.cpp): the walk curves of the rock, edited as in the terrain prototype
    /// Created with the first canvas the material renderer draws (materialShown()); none without it.
    std::unique_ptr<prkos::paint::TerrainLayer> terrainLayer;
    const prkos::LevelTerrain* shownTerrain{}; ///< What terrainLayer paints.
    /// ... and what the buildings leave on it.
    std::shared_ptr<const prkos::terrain::contact::Layer> shownLayer;
    TerrainPreview terrainPreview;                             ///< Generates terrainDraft in the background.
    std::shared_ptr<const prkos::LevelTerrain> previewTerrain; ///< Newest generated terrainDraft.
    /// The brief a gesture or a slider is changing; committed to the session when it ends.
    std::optional<prkos::TerrainBrief> terrainDraft;
    prkos::Id activeCurve;                ///< The selected curve: double-click adds points to it.
    std::optional<CurvePoint> curveDrag;  ///< The point being dragged.
    std::optional<CurvePoint> curveHover; ///< The point under the pointer.
    std::optional<prkos::Ring> trail;     ///< A new curve being drawn.
    bool drawMode{};                      ///< Dragging on empty space draws a new curve.
    bool focusTerrain{};                  ///< Bring the inspector's Terrain tab to the front.
    bool showWalks = true;                ///< Show the walkable lines the generator found.
    /// The mask of the OchreV1 look the rock is painted as, for inspection; it is not part of the level.
    std::optional<prkos::terrain::paint::MaskView> rockMask;
    const char* lookEdit{}; ///< The edit of the Rock look section in terrainDraft, until it is committed.
    /// @brief The Rock look section of the Terrain tab (rockLook.cpp).
    void inspectRockLook(const prkos::TerrainBrief& shown);
    /// @brief Paint the rock as rockMask, where the rock has masks.
    void maskRock();
    /// @brief Pointer input of the Terrain tool.
    void terrainInput(prkos::Camera& camera, prkos::WorldPoint point, float scale, bool hovered);
    /// @brief Follow the session's terrain and the background preview. Call once per frame.
    void updateTerrain(Graphics& graphics);
    /// @return Whether the material renderer draws the canvas: there is a GPU device. Without it the rock is
    /// drawn as a silhouette and the buildings plain.
    bool materialShown(Graphics& graphics) const;
    /// @brief Draw the rock: the preview during a gesture; otherwise with `lit` prepare its tiles for the
    /// material renderer to draw and light (backdrop()), without it fill its silhouette.
    void drawTerrain(SDL_Renderer* renderer, const prkos::Camera& camera, const prkos::Viewport& view,
                     bool lit);
    /// The rock prepared this frame for the material renderer, and the level's daylight.
    prkos::paint::Backdrop backdrop() const;
    bool terrainPrepared{}; ///< In this frame, for backdrop().
    /// The light inside the caves of the published level, worked out again when it changes; the
    /// field of this frame and of the cached picture.
    prkos::LevelDaylight daylight;
    std::shared_ptr<const prkos::geometry::Daylight> light, paintedLight;
    bool paintedRock{};      ///< The cached picture has the finished rock: it may be shown again.
    bool paintedRockTiles{}; ///< The cached picture has rock at all.
    size_t rockUploads{};    ///< Tiles that became textures this frame.
    /// @brief Draw curves, points, joined ends, walkable lines and a stroke in progress.
    void drawTerrainGuides(SDL_Renderer* renderer, const prkos::Camera& camera, const prkos::Viewport& view,
                           float scale);
    /// @brief The inspector's Terrain section: lines, seed, parameters and ground line.
    void inspectTerrain();
    /// @brief Finish a terrain edit: the draft is generated in full on the worker and committed as one
    /// undo step when it is ready (updateTerrain), so the interface never waits for the generator.
    void commitTerrain(const char* what);
    /// @brief Commit a finished draft now, generating it here if the worker has not finished yet. Every
    /// other command calls this first, so it applies to the document including the terrain edit.
    void settleTerrain();
    void applyTerrain();
    /// @brief Forget the draft, its preview and a pending commit; nothing reaches the document.
    void dropTerrainDraft();
    const char* pendingTerrain{};    ///< The edit whose full generation is running, or null.
    std::uint64_t pendingRevision{}; ///< The document revision the pending edit was made on.
    /// @brief Start or continue a draft from the session's brief and request its preview.
    prkos::TerrainBrief& draftTerrain();
    /// @return The brief the canvas shows: the draft during a gesture, otherwise the document's.
    const prkos::TerrainBrief* visibleTerrain() const;
    /// The level's view while a View slider moves; committed as one undo step when it is released.
    std::optional<prkos::Perspective> viewDraft;
    bool pendingView{}; ///< The view is committed once its terrain has been generated on the worker.
    /// @return The view the canvas shows: the draft while a slider moves, otherwise the document's.
    prkos::Perspective visibleView() const;
    /// @brief Finish a view change: the terrain is generated for it on the worker first, as a terrain edit.
    void commitView();
    void applyView();
    /// @brief The inspector's View section: view angle and sun of the rock and the buildings.
    void inspectView();
    /// @return The index of activeCurve in a brief, if it is there.
    std::optional<size_t> activeIndex(const prkos::TerrainBrief& brief) const;
    /// @return One-line usage of the current tool, shown under the toolbar.
    const char* toolHint() const;

    // ---- where buildings meet the rock (buildingContacts.cpp)
    ContactView contactView = ContactView::On;
    ContactWorker contacts;
    /// The last finished result, for the published level or one shortly before it; what was asked of the
    /// worker last.
    std::shared_ptr<const ContactWorker::Done> traces;
    const prkos::LevelTerrain* requestedTerrain{};
    std::optional<std::uint64_t> contactRevision;
    /// @brief Follow the published buildings and rock. Call once per frame, before the rock is shown.
    void updateContacts();
    /// @brief The development view (ContactView::Joints).
    void drawContactGuides(SDL_Renderer* renderer, const prkos::Camera& camera, const prkos::Viewport& view);

    // ---- buildings (buildingTool.cpp): the rooms of cast buildings (prkos/procgen/buildings)
    /// The room being drawn, moved or resized, where it would go now; none outside such a gesture.
    std::optional<prkos::Bounds> roomDraft;
    /// The buildings as the gesture in progress would leave them, their lamps in them (castingDraft()).
    EditSession::Draft draftCast;
    /// @return The buildings and the lamps the canvas shows: those of the gesture in progress or the level's.
    const std::vector<prkos::buildings::Building>& shownBuildings() const {
        return castingDraft() ? draftCast.buildings : session.buildings();
    }
    const std::vector<prkos::lightFixtures::CastLamp>& shownLamps() const {
        return castingDraft() ? draftCast.lamps : session.lamps();
    }
    /// The shown buildings in depth, kept until they, the level's view or the style change: those drawn
    /// in front of the rock (prkos::buildings::drawnInFront(): they cut the terrain, or stand on one that
    /// does), and the others, behind it.
    prkos::buildings::Mesh buildingMesh, hiddenMesh;
    /// Makes them, drawing again only the buildings an edit or a gesture changed.
    prkos::buildings::Extruder extruder;
    struct MeshKey {
        std::uint64_t cast{}; ///< EditSession::castRevision().
        std::optional<prkos::Bounds> draft;
        std::optional<prkos::buildings::Opening> opening, preview;
        std::optional<prkos::buildings::Window> window;
        std::optional<prkos::buildings::Tunnel> tunnel;
        std::optional<prkos::buildings::Platform> platform;
        std::optional<prkos::lightFixtures::Lamp> lamp;
        prkos::Perspective view;
        prkos::paint::FittingView fittings{};
        bool operator==(const MeshKey&) const = default;
    };
    std::optional<MeshKey> meshKey;
    /// The buildings in front of the rock and behind it as the material renderer draws them
    /// (Backdrop::buildings, Backdrop::buildingsBehind) and what the shown buildings take of the rock
    /// (Backdrop::cut), made with the meshes. With the material renderer they are drawn in its pass, in their
    /// material and covered by the rock left in front of them; without it plain, and uncut over the rock.
    std::shared_ptr<const std::vector<prkos::paint::BuildingVertex>> buildingVertices, hiddenVertices;
    std::shared_ptr<const std::vector<prkos::paint::BuildingVertex>> buildingGlass, hiddenGlass;
    /// What the cached picture shows of them.
    struct PaintedBuildings {
        std::shared_ptr<const std::vector<prkos::paint::BuildingVertex>> front, behind;
        prkos::buildings::Material material;
        prkos::terrain::paint::ochre::Settling settling;
        std::shared_ptr<const std::vector<prkos::paint::FixtureLook>> fixtures;
        bool operator==(const PaintedBuildings&) const = default;
    };
    PaintedBuildings paintedBuildings;
    /// The lamps cast into the buildings as shown: their light and their looks.
    struct HungLamps {
        std::uint64_t revision{};
        std::optional<MeshKey> mesh; ///< With which they were shown.
        std::vector<prkos::paint::Lamp> lights;
        std::shared_ptr<const std::vector<prkos::paint::FixtureLook>> looks;
    };
    HungLamps hungLamps;
    const ContactWorker::Done* verticesOf{}; ///< The `traces` buildingVertices were made with.
    std::shared_ptr<const prkos::buildings::CutField> buildingCut;
    prkos::buildings::CutFieldCache cutCache; ///< Samples again only the buildings whose cut changed.
    /// This frame's picture has them, those in front of the rock and those behind it: drawBuildings()
    /// leaves them out.
    bool buildingsPainted{}, hiddenPainted{};
    bool focusBuildings{}; ///< Bring the inspector's Buildings tab to the front.
    BuildingMode buildingMode = BuildingMode::Room;
    /// @brief Switch the Building tool to `mode`, dropping a gesture in progress.
    void chooseBuildingMode(BuildingMode mode);
    /// @return Whether the pointer drives a building room, opening, tunnel, platform or lamp: drawing with
    /// the Building tool, or moving or resizing the selected room, the chosen opening or a part of the
    /// selected tunnel, platform or lamp.
    bool buildingGesture() const;
    /// @return Whether the buildings are shown as a gesture would leave them (draftCast).
    bool castingDraft() const {
        return roomDraft || openingDraft || windowDraft || tunnelPreview || platformPreview || lampDraft ||
               (openingPreview && openingPreview->decision);
    }
    /// @brief Select the building opening under `point` (pickBuildingOpening), else the building room,
    /// ready to be dragged: by an edge or a corner within `tolerance` to resize it, inside to move it.
    /// The `previous` selection wins a shared edge, then the smallest room.
    /// @return Whether there was one.
    bool pickBuildingRoom(prkos::WorldPoint point, double tolerance, const prkos::Id& previous);
    /// @brief Snap the pointer of a building gesture and cast the buildings again where the room
    /// would go now.
    /// @param tolerance How near the pointer structure is picked, as a click picks it.
    void followBuildingGesture(prkos::WorldPoint& point, double reach, double tolerance, bool bypass);
    /// @brief Commit a building gesture released at `point`: the new room, or the moved one.
    void finishBuildingGesture(prkos::WorldPoint point);
    /// @brief Draw the buildings in depth with the level's sun: those that cut the terrain over the rock
    /// (unless the material renderer painted them: buildingsPainted), the others
    /// (`behind`) before the rock. Makes their meshes again when they change.
    void drawBuildings(SDL_Renderer* renderer, const prkos::Camera& camera, const prkos::Viewport& view,
                       bool behind);
    /// @brief Draw the rooms' rectangles: the selected one with its corners, the one in a gesture
    /// where it would go and the lines it snapped to; the openings, the one a click would open marked
    /// and named.
    void drawBuildingGuides(SDL_Renderer* renderer, const prkos::Camera& camera, const prkos::Viewport& view,
                            float scale);
    /// @brief The inspector's Buildings tab: rooms, the selected room and how buildings are cast.
    void inspectBuildings(prkos::Camera& camera);
    /// @brief The selected building room's size and position, in metres, editable.
    void inspectBuildingRoom(prkos::Camera& camera);
    // ---- windows of buildings (buildingWindows.cpp): rectangles on the rear wall of a room or a tunnel,
    // drawn where that wall is seen
    /// @brief A window by its room or tunnel and its place among that one's windows.
    struct WindowPlace {
        prkos::Id owner;
        size_t index{};
        bool operator==(const WindowPlace&) const = default;
    };
    /// The chosen window; while one is drawn, the place after its owner's last. Its owner is `selected` too.
    std::optional<WindowPlace> chosenWindow;
    bool windowGrab{};      ///< It is being drawn, moved or resized.
    bool revealWindow{};    ///< The inspector scrolls to the window just chosen on the canvas.
    unsigned windowEdges{}; ///< The edges (BoxEdge) in the hand; none moves it.
    /// The chosen window as the drag in progress would leave it; none outside such a drag.
    std::optional<prkos::buildings::Window> windowDraft;
    prkos::buildings::WindowKind windowKind = prkos::buildings::WindowKind::Mosaic; ///< Of the next one.
    bool windowInRoof = false; ///< Whether the next one goes into the roof of its room.
    /// @return The windows of a room or a tunnel; null for anything else. Borrowed until the next edit.
    const std::vector<prkos::buildings::Window>* windowsOf(const prkos::Id& owner) const;
    /// @return The chosen window, if it is still there.
    const prkos::buildings::Window* selectedWindow() const;
    /// @return A window as cast in the shown buildings; null where it has no wall.
    const prkos::buildings::CastWindow* castOf(const WindowPlace& place) const;
    /// @return How much higher than its place in the level the rear wall of a room or tunnel is drawn.
    double wallLiftM(const prkos::Id& owner) const;
    /// @brief Choose the smallest window under `point`, ready to be dragged: by an edge within `tolerance`
    /// to resize it or, with `within`, anywhere inside to move it. Only while windows are shown.
    /// @return Whether there was one.
    bool pickBuildingWindow(prkos::WorldPoint point, double tolerance, bool within);
    /// @brief Begin to draw a window on the rear wall under `point`. @return Whether there is one.
    bool startBuildingWindow(prkos::WorldPoint point);
    /// @brief Take the chosen window in the hand at `point` and select its room or tunnel.
    void grabWindow(prkos::WorldPoint point);
    /// @brief Cast the buildings with the chosen window where the pointer takes it, snapped to its room, the
    /// windows beside it and the grid.
    void followWindowGesture(prkos::WorldPoint point, double reach, bool bypass);
    void finishWindowGesture();
    void deleteBuildingWindow();
    /// @return A seed no window of the level has yet.
    std::uint32_t freshWindowSeed() const;
    /// @brief The choice of the next window's kind, in the toolbar and the inspector.
    void chooseWindowKind();
    /// Whether a new window of a room or a tunnel goes into its roof.
    bool newInRoof(const prkos::Id& owner) const;
    void drawWindowGuides(SDL_Renderer* renderer, const prkos::Camera& camera, const prkos::Viewport& view,
                          float scale);
    /// @brief The inspector's section for the windows of a room or tunnel. `wall`: where its rear wall is.
    void inspectWindows(const prkos::Id& owner, const prkos::Bounds& wall);

    /// The opening of a cast building chosen on the canvas, by its place (kind, rooms, wall); kept apart
    /// from `selected`, which names authored objects.
    std::optional<prkos::buildings::Opening> chosenOpening;
    /// What dragging the chosen opening changes: 0 moves it along its track, 1 moves its start (its foot
    /// or left end), 2 its far end.
    int openingEnds{};
    /// The chosen opening as the drag in progress would leave it; none outside such a drag.
    std::optional<prkos::buildings::Opening> openingDraft;
    /// @return The chosen opening as cast, if its place is still there.
    const prkos::buildings::Cut* chosenCut() const;
    /// @brief Choose the opening of a cast building under `point`, ready to be dragged: by an end within
    /// `tolerance` to resize it, elsewhere to move it along its track. Only while openings are shown.
    /// @return Whether there was one.
    bool pickBuildingOpening(prkos::WorldPoint point, double tolerance);
    /// @brief Open the structure nearest `point`, within `tolerance`: a partition, a deck, an outer wall
    /// or a roof, centred on the point where its track allows. A proposal closed there opens again.
    /// @return Whether there was structure to open.
    bool addBuildingOpening(prkos::WorldPoint point, double tolerance);
    /// @brief What a click of the Opening mode would do at a point.
    struct OpeningAdd {
        prkos::buildings::Opening place; ///< Where it opens: kind, rooms, wall.
        /// The decision a click makes there; none where the opening there is open already (a click
        /// chooses it).
        std::optional<prkos::buildings::Opening> decision;
        bool proposed{}; ///< The generator proposes an opening at the place.
        bool reopen{};   ///< It opens a closed opening again.
        bool operator==(const OpeningAdd&) const = default;
    };
    /// What a click would open where the Opening mode's pointer is; draftCast is cast with it.
    std::optional<OpeningAdd> openingPreview;
    /// The places openings can go through (prkos::buildings::openingPlaces) of the revision
    /// `placesRevision`, worked out again when it changes.
    mutable std::vector<prkos::buildings::Cut> places;
    mutable std::optional<std::uint64_t> placesRevision;
    /// @return The opening of the cast buildings within `tolerance` of `point`, the smallest; none.
    const prkos::buildings::Cut* openingAt(prkos::WorldPoint point, double tolerance) const;
    /// @return What a click at `point` would open: the structure nearest it within `tolerance`; none
    /// where there is none.
    std::optional<OpeningAdd> openingToAdd(prkos::WorldPoint point, double tolerance) const;
    /// @brief Show what a click at `point` would open, casting the buildings with it.
    void previewOpening(prkos::WorldPoint point, double tolerance);
    /// @brief Follow a drag of the chosen opening and cast the buildings again as it would leave them.
    void followOpeningGesture(prkos::WorldPoint point, bool bypass);
    /// @brief Commit a drag of the chosen opening.
    void finishOpeningGesture();
    /// @brief Close the chosen opening where it was proposed; remove it where the designer added it.
    void deleteBuildingOpening();
    /// @brief What the level's buildings are cast from: palette, pattern, relief and wear.
    void inspectBuildingMaterial();
    /// @brief The chosen opening: what it joins, where it lies along its track, and whether it is open.
    void inspectBuildingOpening();

    // ---- building tunnels (buildingTunnels.cpp): the Building tool's Tunnel mode and tunnel editing
    prkos::buildings::TunnelLine tunnelLine{}; ///< Where the line of the next tunnel drawn lies across it.
    /// The tunnel being drawn: its points placed so far; none outside drawing.
    std::optional<prkos::buildings::Tunnel> tunnelDraft;
    TunnelSnap tunnelSnap; ///< What the pointer snapped to in the Tunnel mode or a point's drag, shown.
    /// The tunnel being drawn (to the pointer) or edited, as it would be; draftCast is cast with it.
    std::optional<prkos::buildings::Tunnel> tunnelPreview;
    std::optional<TunnelPart> tunnelGrab; ///< The part of the selected tunnel being dragged.
    std::optional<size_t> tunnelPoint;    ///< The selected tunnel's chosen point: Delete removes it.
    /// Text on the canvas by what is being drawn: a tunnel's snap target and active segment, what a click
    /// of the Opening mode would open.
    struct CanvasNote {
        prkos::PixelPoint at; ///< Drawable pixels of the canvas.
        std::string text;
        SDL_Color colour{};
    };
    std::vector<CanvasNote> canvasNotes;
    /// @return The selected building tunnel, if one is.
    const prkos::buildings::Tunnel* selectedTunnel() const;
    /// @brief Show `next` as the tunnel being drawn or edited, casting the buildings with it; none ends it.
    void previewTunnel(std::optional<prkos::buildings::Tunnel> next);
    /// @brief A press of the Tunnel mode: a point of the tunnel being drawn (a double click finishes it),
    /// a handle of the selected tunnel grabbed, or a new tunnel from the snapped point: a branch where
    /// that is on another tunnel.
    void pressTunnel(prkos::WorldPoint raw, prkos::WorldPoint snapped, double tolerance);
    /// @brief Snap the pointer of the Tunnel mode or of a dragged part, and cast the buildings again as
    /// the tunnel would be.
    void followTunnelGesture(prkos::WorldPoint& point, double reach, bool bypass);
    /// @brief Commit a drag of a part of the selected tunnel.
    void finishTunnelGesture();
    /// @brief Commit the tunnel being drawn at its last placed point (Enter, a double click).
    void finishTunnelDraft();
    /// @brief Take back the last placed point of the tunnel being drawn (Backspace).
    void retractTunnelPoint();
    /// @brief Select the building tunnel under `point`, ready to drag the part pressed: the handles of
    /// `previous` first, then the points and lines of every tunnel, or with `space` the clear space
    /// along them. A double click on the selected tunnel's line inserts a point there.
    /// @return Whether there was one.
    bool pickBuildingTunnel(prkos::WorldPoint point, double tolerance, const prkos::Id& previous, bool space);
    /// @brief Delete the selected tunnel's chosen point, or the tunnel.
    void deleteBuildingTunnel();
    /// @brief Draw the tunnels' lines (the floor solid with ticks toward the space, a centre line dashed, a
    /// shaft's axis dash-dotted), the selected one's points and width handles, the snap target and the
    /// active segment's length and slope.
    void drawTunnelGuides(SDL_Renderer* renderer, const prkos::Camera& camera, const prkos::Viewport& view,
                          float scale);
    /// @brief The selected building tunnel's settings and its chosen point, editable.
    void inspectBuildingTunnel(prkos::Camera& camera);

    // ---- building platforms (buildingPlatforms.cpp): the Building tool's Platform mode and platform editing
    /// The platform being drawn: its points placed so far; none outside drawing.
    std::optional<prkos::buildings::Platform> platformDraft;
    PlatformSnap platformSnap; ///< What the pointer snapped to in the Platform mode or a point's drag, shown.
    /// The platform being drawn (to the pointer) or edited, as it would be; draftCast is cast with it.
    std::optional<prkos::buildings::Platform> platformPreview;
    std::optional<PlatformPart> platformGrab; ///< The part of the selected platform being dragged.
    std::optional<size_t> platformPoint;      ///< The selected platform's chosen point: Delete removes it.
    /// @return The selected building platform, if one is.
    const prkos::buildings::Platform* selectedPlatform() const;
    /// @brief Show `next` as the platform being drawn or edited, casting the buildings with it (its
    /// supports in outline); none ends it.
    void previewPlatform(std::optional<prkos::buildings::Platform> next);
    /// @brief A press of the Platform mode: a point of the platform being drawn (a double click finishes
    /// it), a point of the selected platform grabbed, or a new platform from the snapped point.
    void pressPlatform(prkos::WorldPoint raw, prkos::WorldPoint snapped, double tolerance);
    /// @brief Snap the pointer of the Platform mode or of a dragged part, keep the platform one the
    /// generator casts (keepPlatformPoint), and cast the buildings again as it would be.
    void followPlatformGesture(prkos::WorldPoint& point, double reach, bool bypass);
    /// @brief Commit a drag of a part of the selected platform: one undo step, its supports with it.
    void finishPlatformGesture();
    /// @brief Commit the platform being drawn at its last placed point (Enter, a double click).
    void finishPlatformDraft();
    /// @brief Take back the last placed point of the platform being drawn (Backspace).
    void retractPlatformPoint();
    /// @brief Select the building platform under `point`, ready to drag the part pressed: the points and
    /// tops of every platform, or with `space` the slab under them. A double click on the selected
    /// platform's top inserts a point there.
    /// @return Whether there was one.
    bool pickBuildingPlatform(prkos::WorldPoint point, double tolerance, const prkos::Id& previous,
                              bool space);
    /// @brief Delete the selected platform's chosen point, or the platform.
    void deleteBuildingPlatform();
    /// @brief Draw the platforms' tops, the selected one's points, the snap target, the active segment's
    /// length and slope and the places where a support found nothing to stand on.
    void drawPlatformGuides(SDL_Renderer* renderer, const prkos::Camera& camera, const prkos::Viewport& view,
                            float scale);
    /// @brief The selected building platform's settings and its chosen point, editable.
    void inspectBuildingPlatform(prkos::Camera& camera);

    // ---- lamps cast into rooms (lampTool.cpp): the Building tool's Lamp mode, and their editing in both
    // tools. A lamp is drawn where its plane is seen: higher by what the view raises its depth
    std::optional<LampPart> lampPart; ///< The selected lamp's chosen part: Delete removes it.
    bool lampGrab{};                  ///< It is being dragged.
    /// Where the drag in progress asks the lamp to go, and the latest such lamp that can be cast: that one is
    /// shown (draftCast). They differ while the pointer is where the lamp cannot follow.
    std::optional<prkos::lightFixtures::Lamp> lampWish, lampDraft;
    /// Why the latest change of a lamp was not made and where; shown until the next change.
    struct LampRefusal {
        prkos::WorldPoint at; ///< In the level's plane.
        double depthM{};
        std::string why;
        bool operator==(const LampRefusal&) const = default;
    };
    std::optional<LampRefusal> lampRefusal;
    /// @brief What a click of the Lamp mode would do: hang a lamp there, or add a mount to the selected one.
    struct HangPlace {
        prkos::Id room;
        prkos::lightFixtures::MountPlace place;
        prkos::WorldPoint at; ///< In the level's plane.
        double depthM{};
        bool mount{};
    };
    std::optional<HangPlace> hangPlace;
    /// A change that would lose what a hand decided: asked about before it is made (lampDialog()).
    struct LampQuestion {
        prkos::Id mount;        ///< The mount to go, whose contacts need another; or none and
        std::size_t balloons{}; ///< how many balloons are to stay.
    };
    std::optional<LampQuestion> lampQuestion;
    prkos::paint::FittingView lampView{}; ///< What of all lamps the canvas shows.
    bool lampDiagnostics{};               ///< Show how the selected lamp, or without one all, came to be.
    /// @return The selected lamp, if one is.
    const prkos::lightFixtures::Lamp* selectedLamp() const;
    /// @return Its place among the level's lamps. @pre There is one.
    std::size_t selectedLampIndex() const;
    /// @return The level's lamps as shown: with the one a gesture changes as it would be.
    std::vector<prkos::lightFixtures::Lamp> shownFixtures() const;
    /// @return How much higher than its place in the level something at a depth is drawn.
    double liftM(double depthM) const {
        return visibleView().rise * depthM - prkos::walkFrontM;
    }
    /// @return The hollow a room is part of, as cast; null for an unknown one.
    const prkos::buildings::Hollow* hollowOf(const prkos::Id& room) const;
    /// @brief Select the lamp drawn under `point`: of `previous`, if it is one, the part there, ready to be
    /// dragged. @return Whether there was one.
    bool pickLamp(prkos::WorldPoint point, double tolerance, const prkos::Id& previous);
    /// @return Where a click at `point` would hang a lamp or add a mount to the selected one; none away from
    /// the sides of the rooms.
    std::optional<HangPlace> hangAt(prkos::WorldPoint point) const;
    /// @brief A press of the Lamp mode.
    void pressLamp(prkos::WorldPoint point, double tolerance);
    /// @brief Cast the selected lamp as the drag leaves it, or show where a click would hang one.
    void followLampGesture(prkos::WorldPoint point);
    void finishLampGesture();
    /// @brief Hang a lamp, with its own seed or the next with which it can be cast. @return Whether one was.
    bool hangLamp(prkos::lightFixtures::Lamp lamp, const char* said);
    /// @brief Hang the selected lamp in another room too. A mount that would stand on an opening there goes
    /// along its side to where there is wall.
    void copyLamp(const prkos::Id& room);
    /// @brief Change the selected lamp, unless it could not be cast any more: then it stays as it is and
    /// `lampRefusal` says why. @return Whether it was changed.
    bool changeLamp(const prkos::lightFixtures::Lamp& next, const char* said, bool amend = false);
    void refuseLamp(const prkos::lightFixtures::LampProblem& why, const prkos::lightFixtures::Lamp& lamp,
                    const prkos::lightFixtures::CastLamp& tried);
    /// @brief Remove a mount, asking first who holds what a hand gave it.
    void leaveMount(const prkos::Id& mount);
    /// @brief Remove the chosen part of the selected lamp, or the lamp.
    void deleteLamp();
    /// @brief Ask lampQuestion, and do what is answered.
    void lampDialog();
    void drawLampGuides(SDL_Renderer* renderer, const prkos::Camera& camera, const prkos::Viewport& view,
                        float scale);
    /// @brief The selected lamp, editable; how the lamps are shown.
    void inspectLamp(prkos::Camera& camera);
    void inspectLampParts(prkos::lightFixtures::Lamp& next);
    void inspectLampLook(prkos::lightFixtures::Lamp& next);
    void inspectLampView(prkos::Camera& camera);
};
} // namespace foundry
