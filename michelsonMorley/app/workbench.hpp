/// @file
/// @brief The window's composition: one object that owns and wires the studio's services (jobs, watcher,
/// catalog, documents, recovery, session, pictures, the preview with its clock and seed), the four
/// workspaces, the selection of each, the active documents, messages and dialog requests, and runs them
/// once per frame.
/// @details Life cycle (01.4): the constructor reads nothing on the UI thread that could block: it starts
/// the job thread, the watcher and the preview worker, asks for a library scan and for the neutral scene,
/// and opens the session's documents (their texts arrive with later frames). The preview's Aether exists
/// from its first (empty) scenario on; until then the status says "Documents only" with the reason.
/// `update` runs every frame at its start, before any panel: watcher events to the catalog, the store and
/// the pictures; `DocumentStore::tick` (finished jobs, validations, autosaved drafts); save reports to
/// the messages; conflicts and recovery drafts to dialog requests; then the preview (scenario, clock,
/// request, result). Closing: the shell asks `requestQuit`, which raises the unsaved-documents dialog when
/// needed; then the destructor writes the session and stops worker, watcher and jobs (joined), in the
/// reverse order of construction, after the window's textures are released.
///
/// ## Adding a workspace's panels and viewport tools (for the Scene, Lighting and Performance work)
///
/// 1. Write the workspace as a subclass of `Workspace` (app/workspace.hpp) in panels/, e.g.
///    `panels/sceneWorkspace.cpp`, overriding `left`, `right`, `bottom` (under the transport),
///    `toolbar`, `viewportBar`, `dialogs`, `shortcuts` and `inspectorLabel` as needed, and `saves()` for
///    the document kind its Save button writes. Panels are free functions taking `Workbench&` (declare them
///    in panels/panels.hpp); they read state and call studio commands, nothing more.
/// 2. Add it to `makeWorkspaces()` (panels/workspaces.cpp); the order there is the switch's order and the
///    session stores the name.
/// 3. Viewport tools: subclass `ViewportTool` (app/viewportTool.hpp) and push them into the workspace's
///    `tools` in its constructor; the toolbar lists them, the viewport gives the active one the pointer in
///    plane coordinates (`ViewportPointer::world`), its overlay layer after the picture and Esc. The
///    viewport's own picture pan and zoom stay on the wheel and middle button.
/// 4. State shared between workspaces lives here, not in a workspace: `selection(name)` per workspace,
///    `activeDocument(kind)` per kind (what Save applies to), the preview (`preview()`: base scene, mode,
///    clock, seed, view, Inspect Lighting) and the documents (`store()`). A Scene workspace sets the scene
///    it edits with `setSceneDocument(id)`: its working text, when it reads, becomes the preview's base
///    scene (Preview Solo keeps building on it).
/// 5. Drops onto the viewport: the library's rows are drag sources with the payload `effectPayload`
///    (the effect's id as text); accept it in a tool's or workspace's ImGui drop target.
///
/// UI thread only.
///
/// @code
///   Workbench bench({.contentRoot = root, .localFolder = local, .renderer = renderer}, session);
///   while (running) {
///       bench.update(frameSeconds);                  // services, documents, preview
///       drawWindow(bench);                           // the shell calls the workspace's slots
///   }
///   if (bench.requestQuit()) { ... }                 // false: a dialog asks about unsaved documents first
/// @endcode
#pragma once
#include "app/compare.hpp"
#include "app/gpuPreview.hpp"
#include "app/options.hpp"
#include "app/preview.hpp"
#include "app/workspace.hpp"
#include "studio/catalog.hpp"
#include "studio/diagnostics.hpp"
#include "studio/documentStore.hpp"
#include "studio/fileWatch.hpp"
#include "studio/jobs.hpp"
#include "studio/previewInputs.hpp"
#include "studio/recovery.hpp"
#include "studio/session.hpp"
#include "view/pictures.hpp"
#include "view/screenTexture.hpp"

#include <SDL3/SDL.h>

#include <chrono>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <vector>

namespace michelsonMorley {
/// The ImGui drag-and-drop payload type of an effect dragged from the library (the effect's id, no NUL).
inline constexpr const char* effectPayload = "MM_EFFECT";

struct WorkbenchSetup {
    std::filesystem::path contentRoot{};  ///< `assets/`: the documents' root.
    std::filesystem::path localFolder{};  ///< The user's folder: drafts, thumbnails, diagnostics, captures.
    std::filesystem::path sessionFile{};  ///< Empty: the session is neither read nor written.
    SDL_Renderer* renderer = nullptr;     ///< Borrowed: the window's compositor (textures of panels).
    std::filesystem::path shaderFolder{}; ///< Aether's compiled shaders, for the preview's GPU path.
    std::string appVersion = "michelson-morley";
    std::string runtimeVersion = "prkos aether";
};

/// @brief What is selected in one workspace's tree: the document and stable paths of its items.
struct Selection {
    DocumentId document = 0;
    std::vector<std::string> items{}; ///< Stable paths ("emitters[fire]/particle"); "" is the root.
    bool has(const std::string& item) const;
    void only(std::string item);
    void toggle(const std::string& item);
};

/// @brief One line of the message log (status bar, Messages popup).
struct Message {
    enum class Level { Info, Warning, Error } level = Level::Info;
    std::string text{};
    double atSeconds = 0; ///< Since the program started.
};

/// @brief Popups the workbench wants open; the dialogs panel (panels/dialogs.cpp) draws them.
struct DialogRequests {
    std::optional<DocumentId> conflict{};    ///< The conflict dialog of this document.
    std::optional<DocumentId> overwrite{};   ///< Confirm saving over the external revision kept (Keep Local).
    std::optional<DocumentId> diagnostics{}; ///< The diagnostics of this document.
    bool recoveryDrafts = false;             ///< The drafts found at start.
    bool unsaved = false;                    ///< Unsaved documents before quitting.
    DocumentId closing = 0;                  ///< When set, the unsaved dialog closes only this tab.
    std::optional<std::string> error{};      ///< One error that needs to be read (a failed save, ...).
    std::vector<Draft> drafts{};             ///< What the recovery dialog lists.
    std::set<DocumentId> conflictsShown{};   ///< Conflicts already offered (once per conflict).
    std::set<DocumentId> discarded{};        ///< Unsaved documents the user chose to discard on quitting.
};

/// @brief The window's regions as the user sized them (01.2): shares of the window, collapsed or not.
struct Layout {
    float left = .18f, right = .22f, bottom = .2f, libraryShare = .45f;
    bool leftCollapsed = false, rightCollapsed = false, bottomCollapsed = false;
    bool fullViewport = false; ///< The viewport fills the window between the bars.
    bool grid = false;         ///< A 1 m grid over the picture (an overlay: never in clean captures).
    double viewZoom = 1;       ///< The picture's own zoom in the viewport (1: fitted); not the camera's.
    WorldPoint viewPan{};      ///< The picture's own offset, window units.
    void reset() {
        *this = Layout{};
    }
};

class Workbench {
public:
    /// @param session The session read at start (or a fresh one); `setup.sessionFile` says where it goes.
    Workbench(WorkbenchSetup setup, EditorSession session);
    ~Workbench();
    Workbench(const Workbench&) = delete;
    Workbench& operator=(const Workbench&) = delete;

    const WorkbenchSetup& setup() const {
        return config;
    }
    const std::filesystem::path& contentRoot() const {
        return config.contentRoot;
    }

    // ---- Services ---------------------------------------------------------------------------------------
    JobQueue& jobs() {
        return jobQueue;
    }
    FileWatcher& watcher() {
        return fileWatcher;
    }
    const Recovery& recovery() const {
        return drafts;
    }
    /// @return The preview's GPU path. Its pipelines are created on first use.
    const GpuPreview& gpu() const {
        return gpuPath;
    }
    view::PictureCache& pictures() {
        return pictureCache;
    }
    Catalog& catalog() {
        return library;
    }
    DocumentStore& store() {
        return documents;
    }
    const DocumentStore& store() const {
        return documents;
    }
    EffectSources& sources() {
        return effectSources;
    }
    Preview& preview() {
        return previewRun;
    }
    const Preview& preview() const {
        return previewRun;
    }
    EditorSession& session() {
        return editorSession;
    }
    Layout& layout() {
        return regions;
    }
    SDL_Renderer* renderer() const {
        return config.renderer;
    }
    /// @return The texture the viewport shows the preview's picture with.
    view::ScreenTexture& previewTexture() {
        return *previewPicture;
    }
    /// @return The A/B comparison (11): shared by every workspace, updated after the preview each frame.
    CompareBench& compare() {
        return *comparer;
    }

    // ---- Workspaces -------------------------------------------------------------------------------------
    const std::vector<std::unique_ptr<Workspace>>& workspaces() const {
        return spaces;
    }
    Workspace& workspace() {
        return *spaces[shownSpace];
    }
    const Workspace& workspace() const {
        return *spaces[shownSpace];
    }
    std::size_t workspaceIndex() const {
        return shownSpace;
    }
    /// @brief Show a workspace by name (unknown names change nothing). Never resets the preview.
    void showWorkspace(std::string_view name);
    /// @brief User switch: resume the selected workspace's own document and preview.
    void switchWorkspace(std::string_view name);
    /// @return The selection of a workspace (made on first use).
    Selection& selection(std::string_view workspaceName);
    Selection& selection() {
        return selection(workspace().name());
    }

    // ---- Documents --------------------------------------------------------------------------------------
    /// @brief Open a document (relative to the content root or absolute); it becomes the active one of its
    /// kind. Opening a file that is open activates it.
    DocumentId open(const std::filesystem::path& file);
    /// @brief Load a dependency without navigating away from the calling tool.
    DocumentId load(const std::filesystem::path& file);
    /// @brief Navigate to a tab, aligning the workspace, save target and preview.
    void focus(DocumentId id);
    /// @brief Make an open document the active one of its kind (what Save applies to in workspaces that
    /// save that kind).
    void activate(DocumentId id);
    /// @return The active document of a kind, or 0.
    DocumentId activeDocument(DocumentKind kind) const;
    /// @return The document the Save button of the shown workspace saves, or 0.
    DocumentId saveTarget() const;
    /// @brief Save (reports arrive as messages; refusals open the error popup). A document whose text the
    /// user kept over an external revision (Keep Local) opens the overwrite question instead, unless
    /// `options.overwriteExternal` says the user confirmed.
    void save(DocumentId id, SaveOptions options = {});
    void saveAll();
    /// @brief Save As onto a file below the content root (`options.replaceExisting`: the user confirmed
    /// replacing a file that exists).
    void saveAs(DocumentId id, const std::filesystem::path& file, SaveOptions options = {});
    /// @brief A new effect from the built-in template; becomes active.
    DocumentId newEffect();
    /// @brief Duplicate a document (new id, references rewired); the copy becomes active.
    DocumentId duplicate(DocumentId id);
    /// @brief Close at once (the caller asked about unsaved changes).
    void close(DocumentId id);
    /// @brief The scene document the preview's base scene follows (0: the neutral scene).
    void setSceneDocument(DocumentId id);
    DocumentId sceneDocument() const {
        return sceneDoc;
    }

    // ---- Messages and dialogs ---------------------------------------------------------------------------
    void note(std::string text, Message::Level level = Message::Level::Info);
    const std::deque<Message>& messages() const {
        return log;
    }
    DialogRequests& dialogs() {
        return requests;
    }
    /// @return What the app can and cannot do (for diagnostics and the Help menu).
    std::vector<std::string> capabilities() const;
    std::vector<std::string> unavailable() const;
    /// @return Why the preview is not connected, or empty when it is.
    std::string documentsOnlyReason() const;
    /// @return The diagnostics of a document (Copy / Export Diagnostics), without private paths.
    DiagnosticReport diagnostics(DocumentId id) const;
    /// @brief Export Diagnostics: text and JSON below the local folder. @return The JSON file, or empty
    /// with `error` set.
    std::filesystem::path exportDiagnostics(DocumentId id, std::string* error);

    // ---- Frame ------------------------------------------------------------------------------------------
    /// @brief Once per frame before drawing (see the file comment).
    void update(double frameSeconds);
    /// @return Seconds since the workbench was made.
    double seconds() const;

    // ---- Quitting ---------------------------------------------------------------------------------------
    /// @brief The window asks to close. @return Whether it may close now; false opens the unsaved
    /// documents dialog (`automated` never asks: the documents are left as they are).
    bool requestQuit(bool automated = false);
    /// @brief The unsaved-documents dialog finished: quit (true) or stay.
    void finishQuit(bool quit);

    /// @brief Read a picture again as if the watcher had seen it change (Reload of a missing picture: the
    /// catalog, the documents that use it and the picture cache follow). Documents are not read this way:
    /// the store adopts their content only from the watcher.
    void reloadPicture(const std::string& relativePath);

    /// @brief The renderer's device was reset (`SDL_EVENT_RENDER_DEVICE_RESET`): every texture is made again
    /// from what it showed. The preview's last picture is kept on the CPU side, so the last step returns
    /// without a replay.
    void graphicsReset();
    /// @brief The device is lost and this host cannot make it again (`SDL_EVENT_RENDER_DEVICE_LOST`, and the
    /// renderer belongs to the platform layer): nothing is drawn any more, and every modified document is
    /// written as a recovery draft at once. @return How many drafts were queued.
    std::size_t graphicsLost();
    /// @return Whether the window can still be drawn.
    bool graphicsAvailable() const {
        return !deviceLost;
    }
    /// @return Changes with every device reset: a panel that made a texture makes it again.
    std::uint64_t textureGeneration() const {
        return textures;
    }
    /// @return Whether the window should close at the end of this frame.
    bool quitting() const {
        return quitNow;
    }
    /// @brief Write the session (also done by the destructor). @return Empty or the error.
    std::string writeSession();

private:
    void applySession();
    void watcherEvents();
    void fileEvents(const std::vector<FileEvent>& events);
    void collectReports();
    void followSceneDocument();
    void raiseConflicts();
    void loadNeutralScene();

    WorkbenchSetup config;
    EditorSession editorSession;
    Layout regions{};
    std::chrono::steady_clock::time_point started = std::chrono::steady_clock::now();
    // Services in construction order (destroyed in reverse: the worker and the watcher join first).
    JobQueue jobQueue;
    FileWatcher fileWatcher;
    Recovery drafts;
    view::PictureCache pictureCache;
    GpuPreview gpuPath;
    Catalog library;
    DocumentStore documents;
    EffectSources effectSources;
    Preview previewRun;
    std::unique_ptr<view::ScreenTexture> previewPicture;
    std::unique_ptr<CompareBench> comparer;
    std::uint64_t textures = 0;
    bool deviceLost = false;

    std::vector<std::unique_ptr<Workspace>> spaces;
    std::size_t shownSpace = 0;
    std::map<std::string, Selection, std::less<>> selections;
    std::map<DocumentKind, DocumentId> activeByKind;
    std::map<DocumentId, Selection> parkedSelections;
    DocumentId sceneDoc = 0;
    ContentHash sceneRead = 0;
    std::deque<Message> log;
    DialogRequests requests;
    bool quitNow = false;
    bool picturesToConfirm = false;
    std::shared_ptr<bool> alive = std::make_shared<bool>(true); ///< Job completions after the end do nothing.
};
} // namespace michelsonMorley
