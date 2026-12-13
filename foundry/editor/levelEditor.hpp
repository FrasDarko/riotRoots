/// @file
/// @brief Native Foundry workspace for metric authoring, contextual inspection and cached scene composition.
#pragma once
#include "editing/editSession.hpp"
#include "ui/editorUi.hpp"
#include "view/organicView.hpp"
#include "riot/level/spatialSurvey.hpp"
namespace foundry {
/// @brief Coordinates one window's authored session, transient gestures and disposable canvas texture.
/// @details The borrowed window and Graphics must outlive the editor. All calls use the video thread.
class LevelEditor {
public:
    /// @brief Open a validated level or begin an empty document using the current SDL compositor.
    LevelEditor(const char* filename, SDL_Window* window, Graphics& graphics);
    /// @brief Queue platform input. Return false only when the window close should proceed.
    bool event(const SDL_Event& event);
    /// @brief Compose the editor. Scene repaint is limited to changed camera, scene or gesture data.
    void draw(Graphics& graphics, riot::Camera& camera, const riot::Viewport& windowView, float displayScale);
    /// @brief Render a clean gallery frame using the same canvas, culling and published meshes as editing.
    /// @param widthM Horizontal world extent around the camera centre, in metres.
    /// @param look Capture lighting and material inspection channel, applied before drawing.
    /// @param section Hide optical rear pieces to expose the physical cross-section.
    void captureCanvas(Graphics& graphics, riot::Camera& camera, const riot::Viewport& view, double widthM,
                       bool trace, const riot::paint::Appearance& look, bool diagnostics, bool section);
    /// @return True after the user confirms a pending window close.
    bool closing() const {
        return closeApproved;
    }
    /// @return Whether a visible assembly still awaits its first fully textured frame.
    bool loadingMaterials() const {
        return renderStats.pending;
    }
    /// @brief Record edit-to-presentation latency from monotonic SDL ticks.
    void presented(double frameMs, bool trace);

private:
    enum class Tool { Select, Surface, Anchor, Reserve, Region };
    enum class Kind { None, Surface, Anchor, Reservation, Region };
    enum class Prompt { None, Open, Save, Seed, Report, Image };
    std::vector<SDL_Vertex> rockVertices; ///< Reused visible silhouette batch, in drawable pixels.
    std::optional<riot::SurfaceGenerator>
        brushGenerator; ///< New-stroke tool choice, independent of selection.
    EditorUi ui;
    EditSession session;
    Tool tool = Tool::Select;
    Kind kind = Kind::None;
    Prompt prompt = Prompt::None;
    std::filesystem::path file;
    riot::organic::Id selected, fieldSelection;
    std::string roomBoundary = "floor";
    std::set<riot::organic::Id> group;
    std::optional<size_t> selectedVertex;
    /// @brief Inspect a stable generated field and commit supported exceptions after reading its evidence.
    void inspectField();
    unsigned resizeEdges{}; ///< Left, right, top and bottom handle bits for the current metric drag.
    riot::organic::Bounds regionPreview(riot::organic::Bounds bounds) const;
    bool roomSnap = true;
    double roomGridM = .5; ///< Session grid for room creation, moves and resizes, in metres.
    std::optional<double> snapX, snapY;
    std::optional<riot::organic::Bounds> placementBounds;
    std::vector<riot::architecture::RoomOpening> placementOpenings;
    void adjustRoomPointer(riot::WorldPoint& point, double reach, bool bypass);
    void previewRoom(riot::organic::Bounds bounds);
    void choosePurpose(std::string& purpose, bool envelope = true);
    void inspectRegion(const riot::architecture::Region& region);
    riot::organic::Ring draft;
    riot::WorldPoint origin{}, pointer{};
    std::optional<size_t> vertex;
    bool dragging{}, why{}, help{}, inspector = true, dirtyCanvas = true, needsFit = true, closeApproved{};
    bool showPrompt{}, showConfirmation{}, panning{}, focusSelection{};
    std::optional<std::uint64_t> paintedRevision;
    std::string message = "Ready", input, confirmation;
    const char* editName = nullptr;
    Uint64 editStart{};
    static constexpr std::array<std::array<float, 3>, 3> lightDirections{
        {{-.65f, -.61f, .55f}, {.65f, -.61f, .55f}, {-.93f, .17f, .32f}}};
    size_t lightIndex{};
    bool drawRoomEnvelope = true;          ///< Default to the physical room grammar when drawing a region.
    bool excavateNewRooms{};               ///< Explicit brush intent to cut a chamber in grounded rock.
    std::string newPurpose = "hall";       ///< Purpose chosen before drawing the region rectangle.
    std::optional<double> roundingPreview; ///< Transient trim in metres until the slider is released.
    void inspectMorphology();
    void clearMorphologyPreview();
    EditSession::MorphologyScope morphologyScope = EditSession::MorphologyScope::Document;
    std::optional<EditSession::MorphologyPreview> morphologyPreview;
    std::optional<riot::TerrainMorphology> morphologyDraft;
    riot::TerrainMorphology previewedMorphology;
    bool morphologyPreviewPending{};
    Uint64 nextMorphologyPreview{}, morphologyRevision{};
    riot::organic::Id morphologyOwner;
    void surveyPanel(riot::Camera& camera);
    void refreshSurvey();
    riot::SpatialSurvey survey;
    std::optional<std::uint64_t> surveyRevision;
    std::string measuredKey;
    int surveyLayer{};
    bool surveyVisible{}, measureScale{}, overview{};
    bool snapGrid{}, showGrid = true, firstStroke{}, pinMount{};
    bool overlays = true, materialAvailable{};
    riot::paint::Appearance appearance;
    riot::paint::RenderStats renderStats;
    std::optional<std::uint64_t> sceneRevision;
    bool sectionScene{}; ///< The cached scene contains only the front room pieces during section capture.
    std::vector<riot::paint::Instance> scene;
    /// Visible rejection messages borrow static English strings and track the cached camera in drawable
    /// pixels.
    std::vector<std::pair<riot::PixelPoint, std::string>> rejectionLabels;
    Uint64 deferredStart{};
    const char* deferredEdit = nullptr;
    SdlOwner<SDL_Texture, SDL_DestroyTexture> canvas;
    riot::Viewport canvasView{1, 1, 1, 1};
    riot::Camera lastCamera{};
    float lastScale{};
    riot::paint::Appearance paintedAppearance;
    int paintedWidth{}, paintedHeight{};

    double uiMs{}, sceneMs{};
    bool repainted{};
    void cancelGesture();
    void selectAt(riot::WorldPoint point, double tolerance, bool cycleSpaces, bool inspectFields);
    riot::organic::Ring preview() const;
    void action(SDL_Keycode key, riot::Camera& camera, bool saveAs = false);
    void accept(riot::Camera& camera, Graphics& graphics);
    bool confirm(std::string requested);
    void fit(riot::Camera& camera, const riot::Viewport& view, bool selectedOnly = false) const;
    void paintCanvas(Graphics& graphics, const riot::Camera& camera, float scale);
    void drawCanvas(Graphics& graphics, const riot::Camera& camera, const riot::Viewport& view, float scale,
                    bool section = false);
    void workspace(Graphics& graphics, riot::Camera& camera, const riot::Viewport& view, float scale);
    void canvasInput(riot::Camera& camera, riot::PixelPoint cursor, float scale, bool hovered);
    void inspect(riot::Camera& camera, riot::paint::PainterlyRenderer* painter);
    /// @brief Edit inherited appearance on the native inspector and reload registered PNGs on demand.
    void inspectSkins(riot::paint::PainterlyRenderer& painter);
    riot::organic::Id skinRoom, skinElement; ///< Stable selection in the visual inspector only.
    void dialogs(riot::Camera& camera, Graphics& graphics);
    void shortcuts(riot::Camera& camera, bool canvasHovered);
};
} // namespace foundry
