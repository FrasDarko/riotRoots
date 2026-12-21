// The top bar: the app's name, the menus, the open documents with their marks, the Save button naming the
// kind it saves, Aether's status and the workspace switch.
#include "app/workbench.hpp"
#include "panels/panels.hpp"
#include "panels/style.hpp"
#include "view/fileDialogs.hpp"

#include <imgui.h>

#include <algorithm>

namespace michelsonMorley {
namespace aether = prkos::aether;
namespace {
SDL_Window* windowOf(const Workbench& bench) {
    return bench.renderer() ? SDL_GetRenderWindow(bench.renderer()) : nullptr;
}

void takeFileAnswers(Workbench& bench) {
    for (const view::FileAnswer& a : view::takeAnswers()) {
        if (a.tag == "open") {
            bench.open(a.file);
        } else if (a.tag.rfind("save-as:", 0) == 0) {
            const DocumentId id = std::stoull(a.tag.substr(8));
            if (!insideContent(a.file, bench.contentRoot())) {
                bench.note("Save As writes below the content root only (" + bench.contentRoot().string() +
                               ")",
                           Message::Level::Error);
            } else {
                // The system's save dialog asked before it returned a file that exists.
                bench.saveAs(id, a.file, {.replaceExisting = true});
            }
        }
    }
}

void fileMenu(Workbench& bench) {
    if (!ImGui::BeginMenu("File")) {
        return;
    }
    DocumentStore& store = bench.store();
    const DocumentId target = bench.saveTarget();
    Document* doc = store.find(target);
    if (ImGui::MenuItem("New Effect")) {
        bench.newEffect();
    }
    if (ImGui::MenuItem("Open...")) {
        view::askOpenFile(windowOf(bench), bench.contentRoot() / "effects", "open");
    }
    if (ImGui::BeginMenu("Open Recent", !bench.session().recentFiles.empty())) {
        for (const std::string& recent : bench.session().recentFiles) {
            if (ImGui::MenuItem(recent.c_str())) {
                bench.open(recent);
            }
        }
        ImGui::EndMenu();
    }
    ImGui::Separator();
    const std::string kind = kindTitle(bench.workspace().saves());
    if (ImGui::MenuItem(("Save " + kind).c_str(), "Ctrl+S", false, doc != nullptr)) {
        bench.save(target);
    }
    if (ImGui::MenuItem(("Save " + kind + " As...").c_str(), "Ctrl+Shift+S", false, doc != nullptr)) {
        view::askSaveFile(windowOf(bench), doc->path(), "save-as:" + std::to_string(target));
    }
    if (ImGui::MenuItem("Save Draft", nullptr, false, doc != nullptr)) {
        const SaveReport r = store.saveDraft(target);
        bench.note(r.message,
                   r.status == SaveReport::Status::Failed ? Message::Level::Error : Message::Level::Info);
    }
    style::tip(
        "The working text to your local drafts folder, never over the file (an effect with errors can be "
        "kept this way)");
    if (ImGui::MenuItem("Save All")) {
        bench.saveAll();
    }
    ImGui::Separator();
    if (ImGui::MenuItem(("Duplicate " + kind).c_str(), nullptr, false, doc != nullptr)) {
        bench.duplicate(target);
    }
    if (ImGui::MenuItem(("Revert " + kind).c_str(), nullptr, false, doc && doc->base().exists)) {
        store.revert(target);
    }
    style::tip("Read the file again; one history entry, so Undo brings your text back");
    if (ImGui::MenuItem(("Close " + kind).c_str(), nullptr, false, doc != nullptr)) {
        if (doc->modified() || doc->flags().saving) {
            auto& dialog = bench.dialogs();
            dialog.closing = target;
            dialog.discarded.clear();
            dialog.unsaved = true;
        } else {
            bench.close(target);
        }
    }
    ImGui::Separator();
    if (ImGui::MenuItem("Quit", "Ctrl+Q")) {
        bench.requestQuit();
    }
    ImGui::EndMenu();
}

void editMenu(Workbench& bench) {
    if (!ImGui::BeginMenu("Edit")) {
        return;
    }
    Document* doc = bench.store().find(bench.saveTarget());
    const HistoryEntry* undo = doc ? doc->history().undoEntry() : nullptr;
    const HistoryEntry* redo = doc ? doc->history().redoEntry() : nullptr;
    if (ImGui::MenuItem(undo ? ("Undo " + undo->description).c_str() : "Undo", "Ctrl+Z", false,
                        undo != nullptr)) {
        doc->undo();
    }
    if (ImGui::MenuItem(redo ? ("Redo " + redo->description).c_str() : "Redo", "Ctrl+Y", false,
                        redo != nullptr)) {
        doc->redo();
    }
    ImGui::Separator();
    if (ImGui::MenuItem("Diagnostics...", nullptr, false, doc != nullptr)) {
        bench.dialogs().diagnostics = bench.saveTarget();
    }
    style::tip("What an AI tool needs to fix this document: problems by field, revisions, capabilities");
    if (ImGui::MenuItem("Recovery Drafts...")) {
        bench.dialogs().drafts = bench.recovery().list();
        bench.dialogs().recoveryDrafts = true;
    }
    ImGui::EndMenu();
}

void viewMenu(Workbench& bench) {
    if (!ImGui::BeginMenu("View")) {
        return;
    }
    Layout& layout = bench.layout();
    if (ImGui::MenuItem("Reset Layout")) {
        layout.reset();
    }
    ImGui::MenuItem("Full Viewport", "Tab", &layout.fullViewport);
    bool left = !layout.leftCollapsed, right = !layout.rightCollapsed, bottom = !layout.bottomCollapsed;
    if (ImGui::MenuItem("Left Column", nullptr, &left)) {
        layout.leftCollapsed = !left;
    }
    if (ImGui::MenuItem("Inspector", nullptr, &right)) {
        layout.rightCollapsed = !right;
    }
    if (ImGui::MenuItem("Timeline", nullptr, &bottom)) {
        layout.bottomCollapsed = !bottom;
    }
    ImGui::Separator();
    if (ImGui::MenuItem("Fit Picture", "F")) {
        layout.viewZoom = 1;
        layout.viewPan = {};
    }
    ImGui::Separator();
    Renderer& renderer = bench.preview().view.renderer;
    if (ImGui::BeginMenu("Playback light grid")) {
        auto& limit = bench.preview().view.playbackLightLimit;
        const auto choice = [&](const char* label, prkos::aether::GridSize size) {
            if (ImGui::MenuItem(label, nullptr, limit == size)) {
                limit = size;
            }
        };
        choice("Low profile", {});
        choice("Up to 195 x 126", {195, 126});
        choice("Up to 128 x 84", {128, 84});
        choice("Up to 96 x 63", {96, 63});
        ImGui::Separator();
        ImGui::MenuItem("Direct shadows for up to four discs", nullptr,
                        &bench.preview().view.playbackLocalLights);
        style::tip(
            "Faster, harder shadows during GPU playback. Other emitters and diagnostic views use R-HRC.");
        ImGui::EndMenu();
    }
    if (ImGui::MenuItem("Draw on the CPU Reference", nullptr, renderer == Renderer::Cpu)) {
        renderer = Renderer::Cpu;
    }
    style::tip("Aether's renderReference on the preview worker: the reference every GPU result is held to");
    if (ImGui::MenuItem("Draw on the GPU", nullptr, renderer == Renderer::Gpu)) {
        renderer = Renderer::Gpu;
    }
    style::tip("Aether uses " + bench.gpu().status() +
               ". The CPU runs the simulation and draws channels unavailable on the GPU.");
    ImGui::EndMenu();
}

void documentList(Workbench& bench) {
    for (const DocumentId id : bench.store().documents()) {
        if (const Document* d = bench.store().find(id)) {
            if (ImGui::MenuItem((documentLabel(*d) + "##" + std::to_string(id)).c_str(), kindTitle(d->kind()),
                                bench.saveTarget() == id)) {
                bench.focus(id);
            }
        }
    }
}

void windowMenu(Workbench& bench) {
    if (!ImGui::BeginMenu("Window")) {
        return;
    }
    for (std::size_t i = 0; i < bench.workspaces().size(); ++i) {
        const char* name = bench.workspaces()[i]->name();
        if (ImGui::MenuItem(name, nullptr, bench.workspaceIndex() == i)) {
            bench.switchWorkspace(name);
        }
    }
    ImGui::Separator();
    if (ImGui::BeginMenu("Documents")) {
        documentList(bench);
        ImGui::EndMenu();
    }
    ImGui::EndMenu();
}

void helpMenu(Workbench& bench) {
    if (!ImGui::BeginMenu("Help")) {
        return;
    }
    if (ImGui::BeginMenu("What works")) {
        for (const std::string& c : bench.capabilities()) {
            ImGui::BulletText("%s", c.c_str());
        }
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Unavailable, and why")) {
        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 40);
        for (const UnavailableFeature& f : unavailableFeatures()) {
            ImGui::BulletText("%s: %s", f.feature.c_str(), f.reason.c_str());
        }
        ImGui::PopTextWrapPos();
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Shortcuts")) {
        ImGui::TextUnformatted(
            "Ctrl+S save   Ctrl+Shift+S save as   Ctrl+Z undo   Ctrl+Y / Ctrl+Shift+Z redo");
        ImGui::TextUnformatted("Space play / pause   . step forward   , step back   Home restart");
        ImGui::TextUnformatted(
            "F fit the picture   Ctrl+D duplicate   Delete   Esc cancel   Tab full viewport");
        ImGui::TextUnformatted("Text fields keep the keyboard: shortcuts wait until you leave them.");
        ImGui::EndMenu();
    }
    ImGui::Separator();
    ImGui::TextDisabled("content: %s", bench.contentRoot().string().c_str());
    ImGui::TextDisabled("local folder: %s", bench.setup().localFolder.string().c_str());
    ImGui::EndMenu();
}
} // namespace

const char* kindTitle(DocumentKind kind) {
    switch (kind) {
    case DocumentKind::Effect:
        return "Effect";
    case DocumentKind::Scene:
        return "Scene";
    case DocumentKind::Profile:
        return "Profile";
    }
    return "Document";
}

std::string documentLabel(const Document& d) {
    std::string label = d.title();
    const DocumentFlags f = d.flags();
    if (f.loading) {
        label += " (loading)";
    }
    if (f.modified) {
        label += " *";
    }
    if (f.conflict) {
        label += " (conflict)";
    }
    if (f.readOnly) {
        label += " (read only)";
    }
    if (f.missingOnDisk) {
        label += " (deleted on disk)";
    }
    return label;
}

void drawTopBar(Workbench& bench) {
    takeFileAnswers(bench);
    ImGui::PushStyleColor(ImGuiCol_Text, style::teal);
    ImGui::TextUnformatted("MichelsonMorley");
    ImGui::PopStyleColor();
    ImGui::Dummy({8, 0});
    fileMenu(bench);
    editMenu(bench);
    viewMenu(bench);
    windowMenu(bench);
    helpMenu(bench);
    ImGui::Dummy({10, 0});

    // The right side is measured first so the documents get what is left.
    const Workspace& space = bench.workspace();
    const std::string kind = kindTitle(space.saves());
    const DocumentId target = bench.saveTarget();
    const Document* doc = bench.store().find(target);
    const bool compact = ImGui::GetWindowWidth() < 1370;
    const std::string saveLabel =
        "Save " + kind +
        (doc && doc->title().size() <= (compact ? 22u : 42u) ? " (" + doc->title() + ")" : "");
    const bool connected = bench.preview().connected();
    const auto& shownResult = bench.preview().result();
    const bool onGpu = shownResult && shownResult->frame && shownResult->frame->renderer == Renderer::Gpu;
    const std::string status = compact      ? (!connected ? "Offline"
                                               : onGpu    ? "GPU"
                                                          : "CPU")
                               : !connected ? "Documents only"
                               : onGpu      ? "Aether connected (GPU)"
                                            : "Aether connected (CPU reference)";
    const ImGuiStyle& st = ImGui::GetStyle();
    float switchWidth = 0;
    for (const auto& w : bench.workspaces()) {
        switchWidth += ImGui::CalcTextSize(w->name()).x + st.FramePadding.x * 2 + st.ItemSpacing.x;
    }
    const float rightWidth = ImGui::CalcTextSize(saveLabel.c_str()).x + st.FramePadding.x * 2 +
                             ImGui::CalcTextSize(status.c_str()).x + switchWidth + 60;
    const float tabsEnd = ImGui::GetWindowContentRegionMax().x - rightWidth;

    // Exactly one tab describes the destination of Save and Undo.
    for (const DocumentId id : bench.store().documents()) {
        const Document* d = bench.store().find(id);
        if (!d) {
            continue;
        }
        const std::string label = documentLabel(*d) + "##tab" + std::to_string(id);
        const float w = ImGui::CalcTextSize(label.c_str(), nullptr, true).x + st.FramePadding.x * 2;
        if (ImGui::GetCursorPosX() + w + 40 > tabsEnd) {
            if (ImGui::BeginMenu("...")) {
                documentList(bench);
                ImGui::EndMenu();
            }
            break;
        }
        const bool active = target == id;
        ImGui::PushStyleColor(ImGuiCol_Button, active ? style::toVec(IM_COL32(30, 72, 70, 255))
                                                      : ImGui::GetStyleColorVec4(ImGuiCol_MenuBarBg));
        if (ImGui::Button(label.c_str())) {
            bench.focus(id);
        }
        ImGui::PopStyleColor();
        style::tip(std::string(kindTitle(d->kind())) + ": " + d->relativePath() +
                   (active ? " (active: Save applies to it)" : ""));
        ImGui::SameLine(0, 2);
    }

    ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX() + 8, tabsEnd));
    const bool canSave = doc && !doc->flags().loading && !doc->readOnly();
    const std::string why = !doc              ? "No " + kind + " is open in this workspace"
                            : doc->readOnly() ? doc->readOnlyReasons().front().text
                                              : "The document is loading";
    if (style::buttonOr(saveLabel.c_str(), canSave, why.c_str())) {
        bench.save(target);
    }
    if (canSave) {
        style::tip("Writes only this " + kind + " (" + doc->relativePath() + "): Ctrl+S");
    }
    ImGui::Dummy({10, 0});
    ImGui::AlignTextToFramePadding();
    if (connected) {
        style::badge("*", status, style::teal);
        style::tip(onGpu
                       ? "Aether's library and system run on the preview worker; the picture is drawn by "
                         "Aether's GPU passes on " +
                             bench.gpu().status()
                       : std::string("Aether's library and system run on the preview worker; the picture is "
                                     "the CPU reference (View > Draw on the GPU)"));
    } else {
        style::badge("!", status, style::warning);
        style::tip("Preview unavailable: " + bench.documentsOnlyReason() +
                   ". The library, the text, validation and drafts still work.");
    }
    ImGui::Dummy({10, 0});
    for (std::size_t i = 0; i < bench.workspaces().size(); ++i) {
        const char* name = bench.workspaces()[i]->name();
        const bool shown = bench.workspaceIndex() == i;
        ImGui::PushStyleColor(ImGuiCol_Button, shown ? style::toVec(IM_COL32(30, 90, 86, 255))
                                                     : ImGui::GetStyleColorVec4(ImGuiCol_Button));
        if (ImGui::Button(name)) {
            bench.switchWorkspace(name);
        }
        ImGui::PopStyleColor();
        ImGui::SameLine(0, 3);
    }
}
} // namespace michelsonMorley
