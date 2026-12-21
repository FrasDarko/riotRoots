/// @file
/// @brief The open documents: opening, new from a template, duplicate, save (with the conflict check and a
/// temporary file renamed over the target), Save As, Save All, Save Draft, revert, close, external changes
/// and their conflicts, validation of every working text, recovery drafts and duplicate ids.
/// @details Everything is called on the UI thread and returns at once; file work and validation run on
/// the job queue, and their results are applied in `tick()`, which the app calls once per frame at the
/// frame boundary (so a new active revision never appears in the middle of a frame).
///
/// **Validation.** In `tick()` every document whose working text (or picture stamp) differs from its last
/// candidate gets a new candidate: a new generation, validated on the job thread (`validateText` with the
/// app's image probe, the catalog's and the open documents' effect ids, and the scene's or profile's own
/// checks set with `setValidator`). A result whose generation is no longer the document's is dropped, so
/// the active revision goes from A to C and never back to a late B. An invalid result keeps the active
/// revision and shows the problems; a valid one becomes the active revision (or the prepared one while
/// `setApplyLocked(true)`).
///
/// **Saving** (02.4). `save` refuses read-only documents and texts that are not JSON; the job validates the
/// snapshot again and refuses an effect with errors ("never overwrite a valid production effect with a
/// broken one": `saveDraft` writes it to the local drafts instead), reads the disk and compares it with the
/// base revision (a difference is a conflict even when no watcher reported it), writes a temporary file
/// beside the target and renames it over (the revision is checked once more right before the rename). On
/// failure the file on disk and the working copy both stay; the base revision and the save point move only
/// after success, and edits made while the save ran stay modified. Save All writes effects (new ones first)
/// before profiles and scenes, which may reference them, and reports each.
///
/// **External changes** (04.1, 04.2; see reload.hpp): `fileEvents` with the watcher's events; the
/// decisions and the conflict actions are in reload.hpp. Our own saves are recognised by content.
///
/// **Read only.** A schema this build cannot read (checked when a revision comes from disk), and an id that
/// another file of the same kind also uses (both paths are shown; `changeId` resolves it from either side).
///
/// **Recovery.** With a `Recovery`, modified documents are written as periodic drafts every
/// `autosaveEvery`; a draft is also written when a conflict begins and before Load External; a successful
/// save removes that document's periodic draft only.
///
/// @code
///   using namespace michelsonMorley;
///   JobQueue jobs;  FileWatcher watcher;  Recovery recovery(local / "drafts");
///   Catalog catalog({contentRoot}, jobs, images);
///   DocumentStore store({.contentRoot = contentRoot, .jobs = &jobs, .watcher = &watcher,
///                        .catalog = &catalog, .recovery = &recovery, .images = images});
///   DocumentId fx = store.open(contentRoot / "effects/explosion.json");
///   // each frame:
///   for (const FileEvent& e : watcher.drain()) { catalog.fileEvents({&e, 1}); store.fileEvents({&e, 1}); }
///   store.tick();                                  // drains the jobs, validates, applies, autosaves
///   if (const Document* d = store.find(fx); d && d->active()) { preview.play(d->active()->definition); }
///   SaveReport r = store.save(fx);                 // Started, or Refused with the reason
///   for (const SaveReport& done : store.takeReports()) { status(done.message); }
///   store.resolve(fx, ConflictAction::LoadExternal);
/// @endcode
#pragma once
#include "studio/catalog.hpp"
#include "studio/document.hpp"
#include "studio/fileWatch.hpp"
#include "studio/jobs.hpp"
#include "studio/recovery.hpp"
#include "studio/reload.hpp"

#include <chrono>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace michelsonMorley {
/// @brief What the store works with. Everything borrowed must outlive the store.
struct StoreSetup {
    std::filesystem::path
        contentRoot;                  ///< `assets/`: documents live below it; their paths are relative to it.
    JobQueue* jobs = nullptr;         ///< Required.
    FileWatcher* watcher = nullptr;   ///< Optional: open documents and their pictures are watched.
    const Catalog* catalog = nullptr; ///< Optional: known effects and duplicate ids across files.
    const Recovery* recovery = nullptr; ///< Optional: drafts (periodic, conflict, Save Draft, local copies).
    prkos::aether::ImageProbe images;   ///< Optional, thread-safe: picture sizes for validation.
    std::chrono::seconds autosaveEvery{30};
};

struct SaveOptions {
    /// The user confirmed overwriting the external revision of the current conflict (after Keep Local).
    bool overwriteExternal = false;
    /// Save As onto a file that exists: the user confirmed replacing it.
    bool replaceExisting = false;
};

/// @brief What a conflict action did.
struct ResolveResult {
    bool ok = false;
    std::string message;           ///< For people.
    std::filesystem::path written; ///< Save Local Copy, Load External: the copy or draft written.
};

class DocumentStore {
public:
    using Clock = std::chrono::steady_clock;

    explicit DocumentStore(StoreSetup setup);
    ~DocumentStore();
    DocumentStore(const DocumentStore&) = delete;
    DocumentStore& operator=(const DocumentStore&) = delete;

    const std::filesystem::path& contentRoot() const {
        return setup.contentRoot;
    }

    /// @brief Open a file; the same path again returns the document already open (a recovered copy of it
    /// does not count). The text arrives with a later tick(): until then the document is Loading.
    DocumentId open(const std::filesystem::path& file);
    /// @brief A new, unsaved document from a template text (assets/michelsonMorley/templates/) or, without
    /// one, the built-in minimal effect (scenes and profiles: a minimal skeleton with schema, id and name).
    /// The id is made unique among the catalog and the open documents; the proposed file is
    /// `effects/<id>.json`, `michelsonMorley/scenes/<id>.scene.json` or `.../profiles/<id>.profile.json`.
    DocumentId create(DocumentKind kind, std::optional<std::string> templateText = std::nullopt,
                      std::string id = {});
    /// @brief A copy that will live beside the original: a new id, references to the old id inside the
    /// document rewritten, " copy" appended to the name, a new file name. Other documents are not touched.
    /// @return The new document, or 0 when the source is not open or not JSON.
    DocumentId duplicate(DocumentId source);
    /// @brief Open a recovery draft as its own working copy, compared with the disk (a conflict appears when
    /// the disk moved on since the draft's base).
    DocumentId openDraft(const Draft& draft);

    Document* find(DocumentId id);
    const Document* find(DocumentId id) const;
    /// @return The document open on this path (not a recovered copy), or null.
    Document* findByPath(const std::filesystem::path& file);
    /// @return Ids of the open documents, in the order they were opened.
    const std::vector<DocumentId>& documents() const {
        return order;
    }
    /// @brief Close at once (the UI asks about unsaved changes first). Results still out are dropped.
    bool close(DocumentId id);

    SaveReport save(DocumentId id, SaveOptions options = {});
    /// @brief Move the tab to another file on success. A saved effect gets a distinct id for its copy.
    SaveReport saveAs(DocumentId id, const std::filesystem::path& file, SaveOptions options = {});
    /// @brief Save the working text as a local draft (an effect with errors cannot be saved for real).
    SaveReport saveDraft(DocumentId id);
    /// @brief Save every modified document: effects (new first), then profiles, then scenes.
    std::vector<SaveReport> saveAll();
    /// @brief Read the disk again and make it the working text (one history entry: Undo brings back the
    /// local text). Also the manual Reload where no watcher runs.
    void revert(DocumentId id);

    /// @brief External changes from the watcher (documents and pictures).
    void fileEvents(std::span<const FileEvent> events);
    /// @brief One of the conflict actions on the document's current conflict.
    ResolveResult resolve(DocumentId id, ConflictAction action);
    /// @brief Give a document another id (rewrites `id` and the document's references to itself): resolves a
    /// duplicate id from either side. One history entry; allowed while read only for the duplicate.
    EditOutcome changeId(DocumentId id, const std::string& newId);
    /// @brief The preview re-read the pictures of a document: clears its awaiting-refresh list.
    void resourcesRefreshed(DocumentId id);
    /// @brief While locked (A/B comparison, measurement), new valid revisions are prepared, not applied.
    void setApplyLocked(bool locked);
    bool applyLocked() const {
        return locked;
    }
    /// @brief Checks for scenes or profiles (from their owners' parsers); run on the job thread.
    void setValidator(DocumentKind kind, ExtraValidator validator);

    /// @brief Once per frame: apply finished jobs, start validations, refresh duplicate ids, autosave drafts.
    void tick(Clock::time_point now = Clock::now());
    /// @brief Run ticks until no job is out (blocks): tests and shutdown.
    void settle();
    /// @return Finished saves and refusals since the last call, oldest first.
    std::vector<SaveReport> takeReports();
    /// @brief Write a periodic draft of every modified document now, not at the next autosave (the window
    /// cannot be drawn any more, so the user cannot save). @return How many were queued.
    std::size_t draftModified();
    /// @return Grows whenever any document's active revision changes (the preview polls it).
    std::uint64_t activeSerial() const {
        return activeChanges;
    }

private:
    struct SaveSnapshot {
        std::string text;
        ContentHash hash = 0;
        std::uint64_t state = 0;
        std::filesystem::path file;
        std::string relative;
        bool moving = false; ///< Save As: the document moves to `file` on success.
        bool clearsConflict = false;
        std::string sourceId{}, copyId{};
    };
    struct SaveOutcome {
        SaveReport::Status status = SaveReport::Status::Failed;
        std::string message;
        Revision disk; ///< Conflict: what is on disk.
    };

    Document& add(DocumentKind kind, const std::filesystem::path& file);
    void watch(Document& doc);
    void unwatch(Document& doc);
    std::shared_ptr<const std::set<std::string>> knownEffects() const;
    std::string uniqueId(DocumentKind kind, const std::string& wanted) const;
    std::filesystem::path proposedFile(DocumentKind kind, const std::string& id) const;
    void loaded(DocumentId id, ReadResult read, bool asRevert);
    void validate(Document& doc);
    void validated(DocumentId id, Validation result, std::string text);
    void accept(Document& doc, const Revision& disk, bool recordHistory, const std::string& description);
    void external(Document& doc, const Revision& disk);
    SaveReport startSave(Document& doc, SaveSnapshot snapshot, std::optional<ContentHash> expected,
                         bool replaceExisting);
    void saved(DocumentId id, const SaveSnapshot& snapshot, const SaveOutcome& outcome);
    void refreshReadOnly();
    void writeDraft(const Document& doc, const std::string& reason, std::filesystem::path* written = nullptr);
    void report(SaveReport r);

    StoreSetup setup;
    std::map<DocumentId, std::unique_ptr<Document>> opened;
    std::vector<DocumentId> order;
    DocumentId nextId = 1;
    std::map<DocumentKind, ExtraValidator> validators;
    std::vector<SaveReport> reports;
    std::map<DocumentId, SaveOptions> queuedSaves; ///< Saves asked for while another of the same was written.
    std::uint64_t activeChanges = 0;
    bool locked = false;
    std::optional<Clock::time_point> lastAutosave;
    std::shared_ptr<bool> alive = std::make_shared<bool>(true); ///< Completions after destruction do nothing.
};
} // namespace michelsonMorley
