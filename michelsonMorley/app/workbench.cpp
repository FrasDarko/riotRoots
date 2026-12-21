#include "app/workbench.hpp"
#include "panels/panels.hpp"

#include "studio/previewScene.hpp"
#include "studio/qualityProfile.hpp"

#include <algorithm>
#include <cctype>

namespace michelsonMorley {
namespace aether = prkos::aether;
namespace {
constexpr const char* neutralScenePath = "michelsonMorley/scenes/neutral.scene.json";
constexpr std::size_t messageLimit = 200;

std::string lower(std::string_view text) {
    std::string out(text);
    std::transform(out.begin(), out.end(), out.begin(),
                   [](unsigned char c) { return char(std::tolower(c)); });
    return out;
}

/// The scene's and the profile's own readers, as the store's extra validation (on the job thread).
std::vector<Problem> asProblems(const JsonText& document, const std::vector<ReadProblem>& read) {
    std::vector<Problem> out;
    for (const ReadProblem& p : read) {
        Problem problem;
        problem.pointer = p.path;
        problem.stablePath = stablePathOf(document.value(), p.path);
        problem.received = p.received;
        problem.expected = p.expected;
        problem.message = p.text();
        problem.position = document.positionOf(p.path);
        out.push_back(std::move(problem));
    }
    return out;
}

const PanelState* panelOf(const EditorSession& session, std::string_view name) {
    for (const PanelState& p : session.panels) {
        if (p.panel == name) {
            return &p;
        }
    }
    return nullptr;
}
} // namespace

bool Selection::has(const std::string& item) const {
    return std::find(items.begin(), items.end(), item) != items.end();
}

void Selection::only(std::string item) {
    items.assign(1, std::move(item));
}

void Selection::toggle(const std::string& item) {
    const auto at = std::find(items.begin(), items.end(), item);
    if (at != items.end()) {
        items.erase(at);
    } else {
        items.push_back(item);
    }
}

Workbench::Workbench(WorkbenchSetup setup, EditorSession session)
    : config(std::move(setup)), editorSession(std::move(session)), drafts(config.localFolder / "drafts"),
      pictureCache(config.contentRoot), gpuPath(pictureCache, config.shaderFolder, config.renderer),
      library(CatalogRoots{config.contentRoot}, jobQueue, pictureCache.probe(),
              config.localFolder / "thumbnails"),
      documents(StoreSetup{config.contentRoot, &jobQueue, &fileWatcher, &library, &drafts,
                           pictureCache.probe(), std::chrono::seconds(30)}),
      effectSources(jobQueue), previewRun(PreviewSetup{.callbacks = {.images = pictureCache.probe(),
                                                                     .sampler = pictureCache.sampler(),
                                                                     .contentRoot = config.contentRoot,
                                                                     .gpu = gpuPath.renderer()},
                                                       .gpuDisplay = gpuPath.canPresent()}),
      previewPicture(std::make_unique<view::ScreenTexture>(config.renderer)),
      comparer(std::make_unique<CompareBench>(config.renderer)), spaces(makeWorkspaces()) {
    documents.setValidator(DocumentKind::Scene, [](const JsonText& document) {
        return asProblems(document, readSceneJson(document.value()).problems);
    });
    documents.setValidator(DocumentKind::Profile, [](const JsonText& document) {
        return asProblems(document, readProfile(document.text()).problems);
    });
    library.watchWith(fileWatcher);
    library.rescan();
    loadNeutralScene();
    applySession();

    // Recovery drafts are listed on the job thread; the dialog opens when they arrive.
    const Recovery folder = drafts;
    std::shared_ptr<bool> living = alive;
    jobQueue.submit("list recovery drafts", [folder, living, this]() -> JobQueue::Completion {
        auto found = std::make_shared<std::vector<Draft>>(folder.list());
        return [found, living, this] {
            if (*living && !found->empty()) {
                requests.drafts = std::move(*found);
                requests.recoveryDrafts = true;
            }
        };
    });
}

Workbench::~Workbench() {
    *alive = false;
    writeSession();
    // Drafts, copies and saves still queued run to their end while every member they use is alive (the
    // jobs hold the recovery folder and the store by pointer); their completions never run.
    jobQueue.waitIdle();
    jobQueue.shutdown();
    comparer.reset(); // textures before the compositor goes
    previewPicture.reset();
}

double Workbench::seconds() const {
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
}

void Workbench::loadNeutralScene() {
    const std::filesystem::path file = config.contentRoot / neutralScenePath;
    std::shared_ptr<bool> living = alive;
    jobQueue.submit("read the neutral scene", [file, living, this]() -> JobQueue::Completion {
        auto read = std::make_shared<ReadResult>(readWholeFile(file));
        auto scene = std::make_shared<SceneReadResult>();
        if (read->ok) {
            *scene = readScene(read->bytes);
        }
        return [read, scene, living, this] {
            if (!*living) {
                return;
            }
            if (!read->ok) {
                note(std::string("Neutral scene not read (") + neutralScenePath + ": " +
                         (read->exists ? read->error : "missing") + "); using a built-in empty scene",
                     Message::Level::Warning);
            } else if (sceneDoc != 0) {
                return;
            } else if (!scene->ok()) {
                note(std::string("Neutral scene has problems (") + scene->problems.front().text() +
                         "); using what could be read",
                     Message::Level::Warning);
                previewRun.setBaseScene(std::move(scene->scene), neutralScenePath);
            } else {
                previewRun.setBaseScene(std::move(scene->scene), neutralScenePath);
            }
        };
    });
}

void Workbench::applySession() {
    const EditorSession& s = editorSession;
    if (const PanelState* p = panelOf(s, "left")) {
        regions.left = std::clamp(p->size, .08f, .4f);
        regions.leftCollapsed = p->collapsed;
    }
    if (const PanelState* p = panelOf(s, "right")) {
        regions.right = std::clamp(p->size, .1f, .45f);
        regions.rightCollapsed = p->collapsed;
    }
    if (const PanelState* p = panelOf(s, "bottom")) {
        regions.bottom = std::clamp(p->size, .1f, .5f);
        regions.bottomCollapsed = p->collapsed;
    }
    if (const PanelState* p = panelOf(s, "library")) {
        regions.libraryShare = std::clamp(p->size, .15f, .85f);
    }
    regions.viewZoom = std::clamp(s.viewZoom, .1, 40.0);
    regions.viewPan = {s.viewCentreX, s.viewCentreY};
    showWorkspace(s.workspace);
    for (int v = 0; v <= int(aether::View::Bloom); ++v) {
        if (lower(s.debugChannel) == aether::viewName(aether::View(v))) {
            previewRun.view.channel = aether::View(v);
        }
    }
    previewRun.setPausedOutput({s.previewWidth, s.previewHeight});
    previewRun.seed().locked = s.seedLocked;
    previewRun.setSeed(s.seed);
    for (const std::string& relative : s.openDocuments) {
        load(relative);
    }
    for (const std::string& path : s.activeDocuments) {
        if (Document* d = documents.findByPath(config.contentRoot / path)) {
            activate(d->id());
        }
    }
    if (!s.activeDocument.empty()) {
        if (Document* d = documents.findByPath(config.contentRoot / s.activeDocument)) {
            activate(d->id());
        }
    }
    for (const auto& [tree, path] : s.selection) {
        selection(tree).only(path);
    }
    const DocumentId scene = activeDocument(DocumentKind::Scene);
    if (scene) {
        setSceneDocument(scene);
    }
    const bool sceneView =
        s.previewMode == "scene" || (s.previewMode.empty() && workspace().saves() == DocumentKind::Scene);
    if (sceneView && scene) {
        previewRun.playScene();
    } else if (s.previewMode == "solo" || workspace().saves() == DocumentKind::Effect) {
        previewRun.useDocument(activeDocument(DocumentKind::Effect));
        if (!s.soloEffect.empty() && workspace().saves() != DocumentKind::Effect) {
            previewRun.solo(s.soloEffect);
        }
    }
    previewRun.clock().seekStep(std::max<std::int64_t>(0, s.timelineStep));
}

std::string Workbench::writeSession() {
    if (config.sessionFile.empty()) {
        return {};
    }
    EditorSession& s = editorSession;
    s.contentRoot = config.contentRoot.string();
    s.openDocuments.clear();
    s.activeDocuments.clear();
    s.previewMode = previewRun.mode() == PreviewMode::Scene  ? "scene"
                    : previewRun.mode() == PreviewMode::Solo ? "solo"
                                                             : "empty";
    s.soloEffect = s.previewMode == "solo" ? previewRun.soloEffect() : "";
    for (const DocumentId id : documents.documents()) {
        const Document* d = documents.find(id);
        if (d && !d->recovered() && d->base().exists) {
            s.openDocuments.push_back(d->relativePath());
            if (activeDocument(d->kind()) == id) {
                s.activeDocuments.push_back(d->relativePath());
            }
        }
    }
    s.activeDocument.clear();
    if (const Document* d = documents.find(saveTarget()); d && !d->recovered() && d->base().exists) {
        s.activeDocument = d->relativePath();
    }
    s.workspace = workspace().name();
    s.panels = {{"left", regions.left, regions.leftCollapsed},
                {"right", regions.right, regions.rightCollapsed},
                {"bottom", regions.bottom, regions.bottomCollapsed},
                {"library", regions.libraryShare, false}};
    s.selection.clear();
    for (const auto& [tree, chosen] : selections) {
        if (!chosen.items.empty()) {
            s.selection[tree] = chosen.items.front();
        }
    }
    s.timelineStep = previewRun.clock().step();
    s.viewZoom = regions.viewZoom;
    s.viewCentreX = regions.viewPan.x;
    s.viewCentreY = regions.viewPan.y;
    s.debugChannel = aether::viewName(previewRun.view.channel);
    s.previewWidth = previewRun.pausedOutput().width;
    s.previewHeight = previewRun.pausedOutput().height;
    s.seed = previewRun.seed().seed;
    s.seedLocked = previewRun.seed().locked;
    return saveSession(s, config.sessionFile);
}

void Workbench::showWorkspace(std::string_view name) {
    for (std::size_t i = 0; i < spaces.size(); ++i) {
        if (lower(spaces[i]->name()) == lower(name)) {
            shownSpace = i;
        }
    }
}

Selection& Workbench::selection(std::string_view workspaceName) {
    auto found = selections.find(workspaceName);
    if (found == selections.end()) {
        found = selections.emplace(std::string(workspaceName), Selection{}).first;
    }
    return found->second;
}

void Workbench::switchWorkspace(std::string_view name) {
    showWorkspace(name);
    if (workspace().saves() == DocumentKind::Effect) {
        if (const DocumentId id = saveTarget()) {
            focus(id);
        } else {
            previewRun.useDocument(0);
            previewRun.clearPlayback();
        }
    } else if (workspace().saves() == DocumentKind::Scene) {
        if (const DocumentId id = saveTarget()) {
            setSceneDocument(id);
            previewRun.playScene();
        }
    }
}

DocumentId Workbench::open(const std::filesystem::path& file) {
    const DocumentId id = load(file);
    focus(id);
    return id;
}

DocumentId Workbench::load(const std::filesystem::path& file) {
    const std::filesystem::path path = normalPath(file.is_absolute() ? file : config.contentRoot / file);
    const DocumentId id = documents.open(path);
    if (id != 0) {
        activate(id);
        if (insideContent(path, config.contentRoot)) {
            noteRecent(editorSession, contentRelative(path, config.contentRoot));
        }
    }
    return id;
}

void Workbench::activate(DocumentId id) {
    if (const Document* d = documents.find(id)) {
        const char* tree = d->kind() == DocumentKind::Effect  ? "Effect"
                           : d->kind() == DocumentKind::Scene ? "Scene"
                                                              : "Performance";
        Selection& current = selection(tree);
        if (current.document != id) {
            if (Document* previous = documents.find(current.document)) {
                previous->commitLive();
                parkedSelections[current.document] = std::move(current);
            }
            auto saved = parkedSelections.extract(id);
            current = saved.empty() ? Selection{} : std::move(saved.mapped());
            current.document = id;
        }
        activeByKind[d->kind()] = id;
    }
}

void Workbench::focus(DocumentId id) {
    const Document* d = documents.find(id);
    if (!d) {
        return;
    }
    activate(id);
    switch (d->kind()) {
    case DocumentKind::Effect:
        showWorkspace("Effect");
        // Start just past zero so short bursts are visible before the user presses Play.
        previewRun.useDocument(id, 0.15);
        if (!d->stableId().empty()) {
            previewRun.solo(d->stableId());
        } else {
            previewRun.clearPlayback();
        }
        break;
    case DocumentKind::Scene:
        switchWorkspace("Scene");
        break;
    case DocumentKind::Profile:
        showWorkspace("Performance");
        break;
    }
    if (d->conflict() && !d->conflict()->keptLocal) {
        requests.conflict = id;
    }
}

DocumentId Workbench::activeDocument(DocumentKind kind) const {
    const auto found = activeByKind.find(kind);
    if (found == activeByKind.end() || !documents.find(found->second)) {
        return 0;
    }
    return found->second;
}

DocumentId Workbench::saveTarget() const {
    return activeDocument(workspace().saves());
}

void Workbench::save(DocumentId id, SaveOptions options) {
    const Document* d = documents.find(id);
    if (!d) {
        return;
    }
    if (d->conflict() && !d->conflict()->keptLocal) {
        requests.conflict = id;
        return;
    }
    if (d->conflict() && d->conflict()->keptLocal && !options.overwriteExternal) {
        requests.overwrite =
            id; // the user kept their text over an external revision: ask before replacing it
        return;
    }
    const SaveReport r = documents.save(id, options);
    if (r.status == SaveReport::Status::Started) {
        note("Saving " + d->relativePath());
    } else if (r.status != SaveReport::Status::Saved) {
        note(r.message, Message::Level::Error);
        requests.error = r.message;
    }
}

void Workbench::saveAll() {
    for (const SaveReport& r : documents.saveAll()) {
        if (r.status == SaveReport::Status::Refused || r.status == SaveReport::Status::Failed) {
            note(r.message, Message::Level::Error);
            const Document* d = documents.find(r.document);
            if (d && d->conflict() && d->conflict()->keptLocal) {
                requests.overwrite = r.document;
            }
        }
    }
}

void Workbench::saveAs(DocumentId id, const std::filesystem::path& file, SaveOptions options) {
    const SaveReport r = documents.saveAs(id, file, options);
    if (r.status == SaveReport::Status::Refused || r.status == SaveReport::Status::Failed) {
        note(r.message, Message::Level::Error);
        requests.error = r.message;
    }
}

DocumentId Workbench::newEffect() {
    const DocumentId id = documents.create(DocumentKind::Effect);
    focus(id);
    selection().only("emitters[main]");
    showEffectTab(workspace(), 1);
    return id;
}

DocumentId Workbench::duplicate(DocumentId id) {
    const DocumentId copy = documents.duplicate(id);
    if (copy != 0) {
        focus(copy);
    } else {
        note("Duplicate needs an open document whose text is JSON", Message::Level::Warning);
    }
    return copy;
}

void Workbench::close(DocumentId id) {
    const Document* d = documents.find(id);
    if (!d) {
        return;
    }
    const DocumentKind kind = d->kind();
    const bool front = saveTarget() == id;
    previewRun.forgetDocument(id);
    parkedSelections.erase(id);
    requests.conflictsShown.erase(id);
    documents.close(id);
    if (sceneDoc == id) {
        setSceneDocument(0);
    }
    if (activeDocument(kind) == 0) {
        // Another open document of the kind takes the place, if any.
        for (const DocumentId other : documents.documents()) {
            if (const Document* o = documents.find(other); o && o->kind() == kind) {
                activate(other);
            }
        }
    }
    if (!activeDocument(kind)) {
        std::erase_if(selections, [id](const auto& entry) { return entry.second.document == id; });
    } else if (front) {
        focus(activeDocument(kind));
    }
}

void Workbench::setSceneDocument(DocumentId id) {
    if (id) {
        previewRun.useDocument(id);
    }
    if (sceneDoc == id) {
        return;
    }
    sceneDoc = id;
    sceneRead = 0;
    if (id == 0) {
        loadNeutralScene();
    }
}

void Workbench::note(std::string text, Message::Level level) {
    log.push_back({level, std::move(text), seconds()});
    while (log.size() > messageLimit) {
        log.pop_front();
    }
}

std::vector<std::string> Workbench::capabilities() const {
    return {"effect validation by Aether's loader (prkos::aether::parseEffect) with picture sizes",
            "preview by Aether's CPU reference (renderReference) on the preview worker",
            "external changes noticed by polling the content folders",
            "text-preserving edits, undo and redo, recovery drafts"};
}

std::vector<std::string> Workbench::unavailable() const {
    std::vector<std::string> out;
    for (const UnavailableFeature& f : unavailableFeatures()) {
        out.push_back(f.feature + ": " + f.reason);
    }
    return out;
}

std::string Workbench::documentsOnlyReason() const {
    if (previewRun.connected()) {
        return {};
    }
    if (const auto& r = previewRun.result(); r && !r->error.empty()) {
        return "the preview stopped with an error: " + r->error;
    }
    return "Aether's library and system are not made yet (the preview worker has no scenario)";
}

DiagnosticReport Workbench::diagnostics(DocumentId id) const {
    const Document* d = documents.find(id);
    DiagnosticInputs in;
    in.appVersion = config.appVersion;
    in.runtimeVersion = config.runtimeVersion;
    in.capabilities = capabilities();
    in.unavailable = unavailable();
    in.seed = previewRun.seed().seed;
    in.step = previewRun.clock().step();
    in.stepSeconds = previewRun.clock().stepSeconds();
    in.contentRoot = config.contentRoot;
    in.privateFolders = {config.localFolder};
    if (d) {
        in.reproduce = {"open " + d->relativePath() + " in MichelsonMorley",
                        std::string("Preview Solo; seed ") + std::to_string(previewRun.seed().seed) +
                            ", step " + std::to_string(previewRun.clock().step())};
        return diagnose(*d, in);
    }
    return {};
}

std::filesystem::path Workbench::exportDiagnostics(DocumentId id, std::string* error) {
    const Document* d = documents.find(id);
    if (!d) {
        if (error) {
            *error = "no such document";
        }
        return {};
    }
    const DiagnosticReport report = diagnostics(id);
    const std::string stem = (d->stableId().empty() ? std::string("document") : d->stableId()) + "-" +
                             hashText(d->textHash()).substr(0, 8);
    const std::filesystem::path folder = config.localFolder / "diagnostics";
    std::string failed = writeOwnFile(folder / (stem + ".txt"), report.text);
    if (failed.empty()) {
        failed = writeOwnFile(folder / (stem + ".json"), report.json.dump(2) + "\n");
    }
    if (!failed.empty()) {
        if (error) {
            *error = failed;
        }
        return {};
    }
    return folder / (stem + ".json");
}

void Workbench::reloadPicture(const std::string& relativePath) {
    if (std::filesystem::path(relativePath).extension() != ".png") {
        return;
    }
    FileEvent event;
    event.path = normalPath(config.contentRoot / relativePath);
    event.exists = std::filesystem::exists(event.path);
    event.change = event.exists ? FileEvent::Change::Changed : FileEvent::Change::Removed;
    fileEvents({event});
}

void Workbench::watcherEvents() {
    const std::vector<FileEvent> events = fileWatcher.drain();
    if (!events.empty()) {
        fileEvents(events);
    }
}

void Workbench::fileEvents(const std::vector<FileEvent>& events) {
    library.fileEvents(events);
    documents.fileEvents(events);
    for (const FileEvent& e : events) {
        if (e.path.extension() == ".png") {
            pictureCache.changed(e.path);
            previewRun.picturesChanged();
            picturesToConfirm = true;
            note("Picture " + contentRelative(e.path, config.contentRoot) + " " + changeName(e.change));
        }
    }
}

void Workbench::collectReports() {
    for (const SaveReport& r : documents.takeReports()) {
        switch (r.status) {
        case SaveReport::Status::Saved: {
            note(r.message);
            // The store tells the watcher about its own write so that it is not reported back as an
            // external change; the library shares that watch, so it hears of the new revision here.
            FileEvent event;
            event.path = normalPath(config.contentRoot / r.relativePath);
            event.exists = true;
            library.fileEvents({&event, 1});
            break;
        }
        case SaveReport::Status::Conflict:
            note(r.message, Message::Level::Warning);
            requests.conflict = r.document;
            break;
        case SaveReport::Status::Refused:
        case SaveReport::Status::Failed:
            note(r.message, Message::Level::Error);
            requests.error = r.message;
            break;
        case SaveReport::Status::Started:
            break;
        }
    }
}

void Workbench::raiseConflicts() {
    for (const DocumentId id : documents.documents()) {
        const Document* d = documents.find(id);
        if (!d) {
            continue;
        }
        if (!d->conflict()) {
            requests.conflictsShown.erase(id);
        } else if (!d->conflict()->keptLocal && requests.conflictsShown.insert(id).second) {
            requests.conflict = id;
            note(d->relativePath() + " changed on disk while it has local edits: conflict",
                 Message::Level::Warning);
        }
    }
}

void Workbench::followSceneDocument() {
    const Document* d = documents.find(sceneDoc);
    if (!d || d->flags().loading || d->textHash() == sceneRead) {
        return;
    }
    // The same document's text changed (an edit, Undo, a reload): the preview decides between Inspect
    // Lighting and a replay; a newly followed document is another scene.
    const bool edited = sceneRead != 0;
    sceneRead = d->textHash();
    SceneReadResult read = readScene(d->text());
    if (read.ok()) {
        if (edited) {
            previewRun.editBaseScene(std::move(read.scene), d->relativePath());
        } else {
            previewRun.setBaseScene(std::move(read.scene), d->relativePath());
        }
    }
}

void Workbench::update(double frameSeconds) {
    watcherEvents();
    documents.tick();
    // A failed asynchronous open is not an empty, edited document.
    for (std::size_t n = documents.documents().size(); n > 0; --n) {
        const DocumentId id = documents.documents()[n - 1];
        if (const Document* doc = documents.find(id); doc && !doc->loadError().empty()) {
            requests.error = "Could not open " + doc->relativePath() + ": " + doc->loadError();
            note(*requests.error, Message::Level::Error);
            close(id);
        }
    }
    collectReports();
    raiseConflicts();
    followSceneDocument();

    // The Effect workspace previews its active effect alone unless a scene was chosen to play.
    if (std::string_view(workspace().name()) == "Effect" && previewRun.mode() != PreviewMode::Scene) {
        if (const Document* d = documents.find(activeDocument(DocumentKind::Effect))) {
            const std::string id =
                d->active() && d->active()->definition ? d->active()->definition->id : d->stableId();
            if (!id.empty()) {
                previewRun.solo(id);
            }
        }
    }
    previewRun.update(frameSeconds, documents, library, effectSources);
    comparer->update(*this);

    if (picturesToConfirm && previewRun.settled()) {
        picturesToConfirm = false;
        for (const DocumentId id : documents.documents()) {
            if (const Document* d = documents.find(id); d && !d->awaitingRefresh().empty()) {
                documents.resourcesRefreshed(id);
            }
        }
    }
}

bool Workbench::requestQuit(bool automated) {
    if (automated) {
        quitNow = true;
        return true;
    }
    for (const DocumentId id : documents.documents()) {
        if (const Document* d = documents.find(id); d && d->modified()) {
            requests.closing = 0;
            requests.unsaved = true;
            requests.discarded.clear();
            return false;
        }
    }
    quitNow = true;
    return true;
}

void Workbench::finishQuit(bool quit) {
    requests.unsaved = false;
    if (requests.closing) {
        if (quit) {
            close(requests.closing);
        }
        requests.closing = 0;
        return;
    }
    quitNow = quit;
}

void Workbench::graphicsReset() {
    ++textures;
    previewPicture->clear();
    previewPicture->source = ~std::uint64_t(0); // uploaded again from the kept picture
    note("The graphics device was reset; the pictures were made again", Message::Level::Warning);
}

std::size_t Workbench::graphicsLost() {
    if (deviceLost) {
        return 0;
    }
    deviceLost = true;
    previewPicture->clear();
    note("The graphics device was lost: the preview is unavailable", Message::Level::Error);
    return documents.draftModified();
}
} // namespace michelsonMorley
