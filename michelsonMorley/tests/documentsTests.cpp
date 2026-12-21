// Tests of the documents: history, the store (open, save, conflicts, duplicate, read only, Save All,
// closing), reloading of external changes, recovery drafts, diagnostics and the session.
#include "studio/diagnostics.hpp"
#include "studio/documentStore.hpp"
#include "studio/history.hpp"
#include "studio/recovery.hpp"
#include "studio/session.hpp"
#include "tests/studioFixtures.hpp"

using namespace michelsonMorley;
using namespace michelsonMorley::testing;

namespace {
/// A store over a scratch content root with a manual job queue (tests run the jobs).
struct Bench {
    std::filesystem::path root = contentWithFixtures();
    JobQueue jobs{JobQueue::Mode::Manual};
    Recovery recovery{scratchFolder() / "local" / "drafts"};
    DocumentStore store{StoreSetup{root, &jobs, nullptr, nullptr, &recovery, {}, std::chrono::seconds(30)}};

    Document& open(const std::string& relative) {
        const DocumentId id = store.open(root / relative);
        store.settle();
        Document* doc = store.find(id);
        require(doc && !doc->flags().loading, "the document opened");
        return *doc;
    }
    std::string disk(const std::string& relative) const {
        return readText(root / relative);
    }
};

double rateOf(const Document& doc) {
    return doc.json()->value()["emitters"][0]["rate"].get<double>();
}
} // namespace

MM_TEST(historyUndoRedoAndDepth) {
    History history(3);
    require(history.record("one", "a", "0", "1") && history.record("two", "a", "1", "2"), "entries are made");
    require(!history.record("same", "a", "2", "2"), "no entry for a text that did not change");
    require(history.undoEntry()->description == "two", "Undo names the last command");
    require(history.undo() == "1" && history.undo() == "0" && !history.undo(),
            "undo walks back to the start");
    require(history.atSavePoint(), "the start is the saved state");
    require(history.redo() == "1" && !history.atSavePoint(), "redo leaves it");
    history.record("three", "b", "1", "3");
    require(!history.canRedo(), "a new command clears what could be redone");
    history.record("four", "b", "3", "4");
    history.record("five", "b", "4", "5");
    require(history.size() == 3, "at most the depth limit is kept, the oldest go first");
    while (history.undo()) {
    }
    require(!history.atSavePoint(), "a save point beyond the kept entries is unreachable: still modified");
}

MM_TEST(historySliderDragIsOneEntry) {
    // 13.2 Povijest: many moves of one slider, then Undo: one command, back at the saved value.
    Bench b;
    Document& doc = b.open("effects/sparks.json");
    const std::string saved = doc.text();
    require(doc.beginLive("Drag rate", "emitters[spray]/rate").ok, "a live edit starts");
    for (int v = 121; v <= 140; ++v) {
        require(doc.setLiveValue("/emitters/0/rate", v).ok, "each move shows at once");
    }
    require(rateOf(doc) == 140 && doc.history().size() == 0, "while dragging: the value is live, no entries");
    require(doc.commitLive() && doc.history().size() == 1, "released: one entry");
    require(doc.flags().modified, "modified");
    require(doc.undo() && doc.text() == saved && !doc.flags().modified && doc.history().atSavePoint(),
            "Undo is back at the saved text and clears Modified");
    require(doc.redo() && rateOf(doc) == 140, "Redo brings the drag's end back");
    doc.beginLive("Drag rate", "emitters[spray]/rate");
    doc.setLiveValue("/emitters/0/rate", 999);
    require(doc.cancelLive() && rateOf(doc) == 140 && doc.history().size() == 1, "Esc goes back, no entry");
    require(doc.setValue("/emitters/0/rate", 140) && doc.history().size() == 1,
            "setting the same value is no entry");
}

MM_TEST(documentEditOneFieldKeepsTheRest) {
    // 13.2 Dokumenti / MM_02 minimal check: one known field next to one without a UI control; undo, redo,
    // save, read again: only that changed, and the scene and the profile are untouched.
    Bench b;
    writeText(b.root / "michelsonMorley/scenes/test.scene.json",
              "{\"schema\": \"michelson-morley.scene/1\", \"id\": \"t\"}\n");
    writeText(b.root / "michelsonMorley/profiles/p.profile.json",
              "{\"schema\": \"michelson-morley.profile/1\"}\n");
    const std::string scene = b.disk("michelsonMorley/scenes/test.scene.json");
    const std::string profile = b.disk("michelsonMorley/profiles/p.profile.json");
    Document& doc = b.open("effects/explosion.json");
    const std::string original = doc.text();
    require(doc.setValue("/emitters/1/particle/friction", 0.25).ok, "a field the file leaves out is added");
    require(doc.undo() && doc.text() == original && doc.redo(), "undone and done again");
    require(b.store.save(doc.id()).status == SaveReport::Status::Started, "saving starts");
    b.store.settle();
    require(doc.lastSave()->status == SaveReport::Status::Saved, "saved: " + doc.lastSave()->message);
    const std::string written = b.disk("effects/explosion.json");
    Json expected = JsonText::parse(original)->value();
    expected["emitters"][1]["particle"]["friction"] = 0.25;
    require(JsonText::parse(written)->value() == expected,
            "only the edited field differs after reading again");
    require(written.find(original.substr(0, original.find("\"debris\""))) == 0,
            "the bytes before it are the same");
    require(!doc.flags().modified && doc.base().text == written, "the base revision is what was written");
    require(b.disk("michelsonMorley/scenes/test.scene.json") == scene &&
                b.disk("michelsonMorley/profiles/p.profile.json") == profile,
            "the scene and the profile are untouched");
}

MM_TEST(saveUsesTemporaryAndRename) {
    Bench b;
    Document& doc = b.open("effects/sparks.json");
    const std::string before = doc.text();
    // A second name of the same file: a write in place would change it too, a rename leaves it alone.
    std::filesystem::create_hard_link(b.root / "effects/sparks.json", b.root / "sparks-link.bak");
    doc.setValue("/emitters/0/rate", 200);
    b.store.save(doc.id());
    b.store.settle();
    require(doc.lastSave()->status == SaveReport::Status::Saved, "saved");
    require(b.disk("effects/sparks.json") == doc.text(), "the file holds the working text");
    require(readText(b.root / "sparks-link.bak") == before,
            "the old file was replaced by a rename, not rewritten");
    for (const auto& item : std::filesystem::directory_iterator(b.root / "effects")) {
        require(item.path().filename().string().find(".mm-") == std::string::npos,
                "no temporary file is left");
    }
}

MM_TEST(saveFindsAConflictWithoutAnEvent) {
    Bench b;
    Document& doc = b.open("effects/sparks.json");
    doc.setValue("/emitters/0/rate", 150);
    const std::string theirs =
        replaced(b.disk("effects/sparks.json"), "\"duration\": 0.5", "\"duration\": 0.75");
    writeText(b.root / "effects/sparks.json", theirs); // an editor saved; no watcher told us
    b.store.save(doc.id());
    b.store.settle();
    require(doc.lastSave()->status == SaveReport::Status::Conflict,
            "the save found the change: " + doc.lastSave()->message);
    require(b.disk("effects/sparks.json") == theirs, "their file is untouched");
    require(rateOf(doc) == 150 && doc.flags().conflict && doc.flags().modified,
            "our text is kept, in conflict");
    require(doc.conflict()->external.text == theirs && doc.conflict()->diffAvailable,
            "with the external revision");
}

MM_TEST(saveFailureKeepsBothTexts) {
    Bench b;
    Document& doc = b.open("effects/sparks.json");
    const std::string original = doc.text();
    doc.setValue("/emitters/0/rate", 175);
#ifdef _WIN32
    // Directory permissions do not prevent replacement on Windows. A read-only target does.
    const auto protectedPath = doc.path();
#else
    const auto protectedPath = b.root / "effects";
#endif
    std::filesystem::permissions(protectedPath,
                                 std::filesystem::perms::owner_read | std::filesystem::perms::owner_exec);
    b.store.save(doc.id());
    b.store.settle();
    std::filesystem::permissions(protectedPath, std::filesystem::perms::owner_all);
    require(doc.lastSave()->status == SaveReport::Status::Failed,
            "writing into a read-only folder fails: " + doc.lastSave()->message);
    require(b.disk("effects/sparks.json") == original, "the file on disk is the original");
    require(rateOf(doc) == 175 && doc.flags().modified && doc.base().text == original,
            "the working copy and the base revision are as they were");
    const std::vector<SaveReport> reports = b.store.takeReports();
    require(reports.size() == 1 && reports[0].message.find("effects/sparks.json") != std::string::npos,
            "the report names the document");
}

MM_TEST(saveDuringEditsKeepsLaterEditsModified) {
    Bench b;
    Document& doc = b.open("effects/sparks.json");
    doc.setValue("/emitters/0/rate", 130);
    const std::string snapshot = doc.text();
    b.store.save(doc.id());
    doc.setValue("/emitters/0/rate", 140); // while the save job waits
    b.store.settle();
    require(b.disk("effects/sparks.json") == snapshot && doc.base().text == snapshot,
            "the snapshot was written");
    require(doc.flags().modified && rateOf(doc) == 140, "the later edit stays modified");
    require(doc.undo() && !doc.flags().modified && doc.history().atSavePoint(),
            "its Undo is the saved state");
}

MM_TEST(saveRefusesBrokenEffects) {
    Bench b;
    Document& doc = b.open("effects/sparks.json");
    const std::string original = doc.text();
    doc.setValue("/emitters/0/particle/lifetime", -1);
    b.store.settle();
    require(!doc.problems().empty() &&
                doc.problems().front().stablePath == "emitters[spray]/particle/lifetime",
            "the problem names the field by identity");
    require(doc.problems().front().position.line > 1, "and its line");
    require(doc.active() && doc.active()->hash == contentHash(original) && doc.flags().previewOutdated,
            "the preview keeps the last valid revision");
    b.store.save(doc.id());
    b.store.settle();
    require(doc.lastSave()->status == SaveReport::Status::Refused &&
                b.disk("effects/sparks.json") == original,
            "a broken effect never replaces a valid one");
    require(b.store.saveDraft(doc.id()).status == SaveReport::Status::Saved, "Save Draft is offered instead");
    b.store.settle();
    bool found = false;
    for (const Draft& d : b.recovery.list()) {
        found = found || (d.reason == "draft" && d.text == doc.text());
    }
    require(found, "the draft holds the broken text, outside the content");
}

MM_TEST(openSamePathTwiceAndDuplicate) {
    Bench b;
    const std::string text = R"({"schema": "prkos.aether.effect/1", "id": "chain", "name": "Chain",
 "emitters": [{"id": "a", "bursts": [{"at": 0, "count": 1}], "events": [{"on": "death", "effect": "chain"}]}]}
)";
    writeText(b.root / "effects/chain.json", text);
    Document& doc = b.open("effects/chain.json");
    require(b.store.open(b.root / "effects/../effects/chain.json") == doc.id(),
            "the same path opens the same copy");
    const DocumentId copyId = b.store.duplicate(doc.id());
    b.store.settle();
    const Document& copy = *b.store.find(copyId);
    const Json& value = copy.json()->value();
    require(copy.stableId() == "chain-copy" && value["name"] == "Chain copy", "a new id and name");
    require(value["emitters"][0]["events"][0]["effect"] == "chain-copy", "its reference to itself follows");
    require(copy.relativePath() == "effects/chain-copy.json" && !copy.base().exists && copy.flags().modified,
            "a new file, not yet written");
    require(doc.text() == text && b.disk("effects/chain.json") == text, "the original is untouched");
    const DocumentId fresh = b.store.create(DocumentKind::Effect);
    require(b.store.find(fresh)->stableId() == "new-effect", "a new effect from the built-in template");
    const DocumentId again = b.store.create(DocumentKind::Effect);
    require(b.store.find(again)->stableId() == "new-effect-2", "ids of new documents are unique");
    b.store.settle();
    require(b.store.find(fresh)->active().has_value(), "the built-in template is a valid effect");
}

MM_TEST(newerSchemaIsReadOnly) {
    Bench b;
    writeText(b.root / "effects/future.json", readText(aetherFixtures() / "invalid/schema.json"));
    Document& doc = b.open("effects/future.json");
    require(doc.readOnly() && doc.readOnlyReasons().front().cause == ReadOnlyReason::Cause::Schema,
            "a newer schema opens read only");
    const std::string& why = doc.readOnlyReasons().front().text;
    require(why.find("newer") != std::string::npos && why.find("no migration") != std::string::npos,
            "and says why and that no migration exists: " + why);
    require(!doc.setValue("/id", "now"), "edits are refused");
    require(b.store.save(doc.id()).status == SaveReport::Status::Refused, "so is saving");
}

MM_TEST(duplicateIdsAreReadOnlyUntilResolved) {
    Bench b;
    writeText(b.root / "effects/sparks-broken.json",
              readText(aetherFixtures() / "invalid/sparks-broken.json"));
    Document& a = b.open("effects/sparks.json");
    Document& c = b.open("effects/sparks-broken.json");
    b.store.tick();
    require(a.readOnly() && c.readOnly(), "both documents that claim the id are read only");
    require(a.readOnlyReasons().front().otherPaths ==
                    std::vector<std::string>{"effects/sparks-broken.json"} &&
                c.readOnlyReasons().front().otherPaths == std::vector<std::string>{"effects/sparks.json"},
            "each shows the other path");
    require(b.store.changeId(c.id(), "sparks-old").ok, "Change Id resolves it from one side");
    b.store.tick();
    require(!a.readOnly() && !c.readOnly(), "both are editable again");
    require(c.undo() && c.stableId() == "sparks", "the change is one history entry");
    b.store.tick();
    require(c.readOnly() && c.redo(), "Undo and Redo work while read only for a duplicate id");
}

MM_TEST(saveAllOrdersEffectsBeforeScenes) {
    Bench b;
    writeText(b.root / "michelsonMorley/scenes/test.scene.json",
              "{\"schema\": \"michelson-morley.scene/1\", \"id\": \"t\", \"instances\": []}\n");
    Document& scene = b.open("michelsonMorley/scenes/test.scene.json");
    Document& sparks = b.open("effects/sparks.json");
    scene.setValue("/name", "Test scene");
    sparks.setValue("/emitters/0/rate", 90);
    const DocumentId fresh = b.store.create(DocumentKind::Effect);
    b.store.tick();
    b.jobs.waitIdle();
    b.store.tick();
    const std::vector<SaveReport> started = b.store.saveAll();
    require(started.size() == 3, "three modified documents");
    require(started[0].document == fresh && started[1].document == sparks.id() &&
                started[2].document == scene.id(),
            "new effects, then effects, then scenes");
    const std::vector<std::string> labels = b.jobs.pendingLabels();
    require(labels.size() == 3 && labels[0] == "save effects/new-effect.json" &&
                labels[1] == "save effects/sparks.json" &&
                labels[2] == "save michelsonMorley/scenes/test.scene.json",
            "and the job queue writes them in that order");
    b.store.settle();
    require(b.store.takeReports().size() == 3, "each is reported");
    require(std::filesystem::exists(b.root / "effects/new-effect.json"), "the new effect was written");
}

MM_TEST(closingDropsLateResults) {
    // 13.2 Zatvaranje: a result that arrives after its document closed touches nothing.
    Bench b;
    Document& doc = b.open("effects/sparks.json");
    const DocumentId id = doc.id();
    doc.setValue("/emitters/0/rate", 99);
    b.store.tick();   // validation submitted
    b.store.save(id); // and a save
    require(b.store.close(id) && !b.store.find(id), "closed at once");
    b.jobs.waitIdle();
    b.store.tick(); // their completions find no document
    require(!b.store.find(id), "nothing came back to life");
    const std::vector<SaveReport> reports = b.store.takeReports();
    require(reports.size() == 1 && reports[0].status == SaveReport::Status::Saved,
            "the save that was already out still reports what it wrote");
}

MM_TEST(reloadNeverGoesBackToAStaleCandidate) {
    // MM_04 minimal check: A accepted, then an incomplete B and a valid C; results out of order.
    Bench b;
    Document& doc = b.open("effects/sparks.json");
    const std::filesystem::path file = b.root / "effects/sparks.json";
    const std::string a = doc.text();
    require(doc.active() && doc.active()->hash == contentHash(a), "A is active");
    const std::string incomplete = a.substr(0, a.size() / 2);
    const std::string c = replaced(a, "\"rate\": 120", "\"rate\": 130");
    const FileEvent eventB = changedTo(file, incomplete);
    b.store.fileEvents({&eventB, 1});
    b.store.tick(); // candidate B out
    const FileEvent eventC = changedTo(file, c);
    b.store.fileEvents({&eventC, 1});
    b.store.tick(); // candidate C out
    require(b.jobs.pendingLabels().size() == 2, "both candidates are out");
    b.jobs.runPending(1); // C finishes first
    b.store.tick();
    require(doc.active()->hash == contentHash(c), "A -> C");
    b.jobs.runPending(0); // B comes late
    b.store.tick();
    require(doc.active()->hash == contentHash(c) && doc.problems().empty() && !doc.refused(),
            "never back to B, and B's problems are not shown as C's");
    require(doc.text() == c && !doc.flags().modified && !doc.flags().previewOutdated,
            "the preview is current");
    // In order: B's refusal shows while it is current, and C replaces it.
    const FileEvent eventB2 = changedTo(file, incomplete);
    b.store.fileEvents({&eventB2, 1});
    b.store.settle();
    require(doc.refused() && doc.active()->hash == contentHash(c),
            "an invalid B keeps C active and says why");
    require(doc.flags().previewOutdated, "the preview is marked as an earlier revision");
}

MM_TEST(reloadConflictLosesNothing) {
    // 13.2 Sukob i učitavanje: local and external edit of the same field.
    Bench b;
    Document& doc = b.open("effects/sparks.json");
    const std::filesystem::path file = b.root / "effects/sparks.json";
    doc.setValue("/emitters/0/rate", 150);
    const std::string local = doc.text();
    const std::string theirs = replaced(doc.base().text, "\"rate\": 120", "\"rate\": 90");
    const FileEvent event = changedTo(file, theirs);
    b.store.fileEvents({&event, 1});
    require(doc.flags().conflict && doc.text() == local, "a conflict; the local text stays");
    const FieldChange* rate = nullptr;
    for (const FieldChange& change : doc.conflict()->diff.changes) {
        rate = change.path == "emitters[spray]/rate" ? &change : rate;
    }
    require(rate && rate->conflict && rate->local == Json(150) && rate->external == Json(90) &&
                rate->base == Json(120),
            "the diff shows the field changed on both sides");
    require(b.store.save(doc.id()).status == SaveReport::Status::Refused, "saving waits for a choice");
    const ResolveResult loaded = b.store.resolve(doc.id(), ConflictAction::LoadExternal);
    require(loaded.ok && doc.text() == theirs && !doc.flags().modified && !doc.flags().conflict,
            "Load External takes their text as base and working copy");
    require(doc.undo() && doc.text() == local && doc.flags().modified, "Undo brings the local text back");
    b.store.settle();
    int drafts = 0;
    for (const Draft& d : b.recovery.list()) {
        drafts += d.text == local ? 1 : 0;
    }
    require(drafts == 2,
            "the local text was also kept as drafts: when the conflict began and before loading");

    // Keep Local: saving over their revision needs a confirmation.
    const std::string third = replaced(theirs, "\"rate\": 90", "\"rate\": 60");
    writeText(file, third);
    const FileEvent again = changedTo(file, third);
    b.store.fileEvents({&again, 1});
    require(b.store.resolve(doc.id(), ConflictAction::KeepLocal).ok, "Keep Local");
    require(b.store.save(doc.id()).status == SaveReport::Status::Refused,
            "a plain save does not overwrite them");
    const ResolveResult copy = b.store.resolve(doc.id(), ConflictAction::SaveLocalCopy);
    require(copy.ok && !copy.written.empty(), "Save Local Copy");
    b.store.save(doc.id(), {.overwriteExternal = true});
    b.store.settle();
    require(doc.lastSave()->status == SaveReport::Status::Saved && b.disk("effects/sparks.json") == local,
            "with the confirmation it is written");
    require(readText(copy.written) == local && !insideContent(copy.written, b.root),
            "the copy is outside the content");
}

MM_TEST(reloadAdoptsAndRecognisesOwnSaves) {
    Bench b;
    Document& doc = b.open("effects/sparks.json");
    const std::filesystem::path file = b.root / "effects/sparks.json";
    const std::string theirs = replaced(doc.text(), "\"rate\": 120", "\"rate\": 80");
    writeText(file, theirs);
    const FileEvent event = changedTo(file, theirs);
    b.store.fileEvents({&event, 1});
    require(doc.text() == theirs && !doc.flags().modified, "no local edits: the external text is adopted");
    require(doc.undo() && doc.flags().modified, "as one history entry");
    doc.redo();
    doc.setValue("/emitters/0/rate", 70);
    b.store.save(doc.id());
    const FileEvent own = changedTo(file, doc.text()); // the watcher sees our save before it completes
    b.store.fileEvents({&own, 1});
    require(!doc.flags().conflict, "our own save is recognised by its content");
    b.store.settle();
    require(!doc.flags().modified && doc.base().text == doc.text(), "and confirmed by its completion");
    const FileEvent gone{normalPath(file), FileEvent::Change::Removed, false, 0, {}, false};
    b.store.fileEvents({&gone, 1});
    require(doc.flags().missingOnDisk && doc.flags().conflict && rateOf(doc) == 70,
            "a deleted file keeps the working copy and asks before writing it again");
    require(!b.store.resolve(doc.id(), ConflictAction::LoadExternal).ok, "there is nothing external to load");
}

MM_TEST(pictureChangeRefreshesWithoutTouchingText) {
    Bench b;
    Document& doc = b.open("effects/explosion.json");
    const std::string text = doc.text();
    FileEvent picture;
    picture.path = normalPath(b.root / "effects/textures/fireball.png");
    picture.exists = true;
    picture.hash = 7;
    b.store.fileEvents({&picture, 1});
    require(doc.text() == text &&
                doc.awaitingRefresh() == std::vector<std::string>{"effects/textures/fireball.png"},
            "the text stays; the picture awaits the preview");
    require(doc.flags().previewOutdated, "the preview is not faithful until then");
    b.store.settle();
    require(doc.active()->resourceStamp == doc.resourceStamp(),
            "the effect was validated again with the picture");
    b.store.resourcesRefreshed(doc.id());
    require(!doc.flags().previewOutdated, "after the preview re-read it");
}

MM_TEST(applyWaitsForALockedComparison) {
    Bench b;
    Document& doc = b.open("effects/sparks.json");
    const ContentHash before = doc.active()->hash;
    b.store.setApplyLocked(true);
    doc.setValue("/emitters/0/rate", 95);
    b.store.settle();
    require(doc.active()->hash == before && doc.prepared() && doc.prepared()->hash == doc.textHash(),
            "while locked, the new revision is prepared, not applied");
    const std::uint64_t serial = b.store.activeSerial();
    b.store.setApplyLocked(false);
    require(doc.active()->hash == doc.textHash() && b.store.activeSerial() > serial,
            "applied when the lock ends");
}

MM_TEST(recoveryDraftRoundTrip) {
    Bench b;
    Document& doc = b.open("effects/sparks.json");
    doc.setValue("/emitters/0/rate", 111);
    const auto start = DocumentStore::Clock::now();
    b.store.tick(start);
    b.store.tick(start + std::chrono::seconds(31)); // a periodic draft is due
    b.jobs.waitIdle();
    std::vector<Draft> drafts = b.recovery.list();
    require(drafts.size() == 1 && drafts[0].reason == "periodic" && drafts[0].text == doc.text() &&
                drafts[0].base.hash == doc.base().hash && drafts[0].relativePath == "effects/sparks.json",
            "the draft holds the text and its base revision");
    const std::optional<Draft> decoded = Recovery::decode(Recovery::encode(drafts[0]));
    require(decoded && decoded->text == drafts[0].text && decoded->base.text == drafts[0].base.text,
            "encode and decode are inverse");

    const DocumentId copyId = b.store.openDraft(drafts[0]);
    b.store.settle();
    const Document& copy = *b.store.find(copyId);
    require(copy.recovered() && copy.title() == "sparks.json (recovered)" && copy.text() == doc.text() &&
                !copy.flags().conflict,
            "a separate working copy; the disk is still its base");
    writeText(b.root / "effects/sparks.json", replaced(doc.base().text, "\"rate\": 120", "\"rate\": 10"));
    const DocumentId later = b.store.openDraft(drafts[0]);
    b.store.settle();
    require(b.store.find(later)->flags().conflict && b.store.find(later)->conflict()->diffAvailable,
            "a disk that moved on since the draft shows the conflict and its diff");
    writeText(b.root / "effects/sparks.json", doc.base().text);
    b.store.save(doc.id());
    b.store.settle();
    const std::vector<Draft> left = b.recovery.list();
    require(std::none_of(left.begin(), left.end(), [](const Draft& d) { return d.reason == "periodic"; }),
            "a successful save removes the document's periodic draft");
}

MM_TEST(diagnosticsHaveNoAbsolutePaths) {
    Bench b;
    writeText(b.root / "effects/sparks-broken.json",
              readText(aetherFixtures() / "invalid/sparks-broken.json"));
    Document& doc = b.open("effects/sparks-broken.json");
    b.store.settle();
    DiagnosticInputs in;
    in.appVersion = "michelson-morley test";
    in.runtimeVersion = "prkos test";
    in.capabilities = {"CPU reference preview"};
    in.unavailable = {"GPU timings: SDL GPU has no timer queries"};
    in.seed = 4821;
    in.step = 25;
    in.stepSeconds = 1.0 / 60;
    in.reproduce = {"open " + b.root.string() + "/effects/sparks-broken.json", "press Play"};
    in.contentRoot = b.root;
    in.privateFolders = {scratchFolder()};
    const DiagnosticReport report = diagnose(doc, in);
    const std::string json = report.json.dump();
    for (const std::string& text : {report.text, json}) {
        require(text.find(b.root.string()) == std::string::npos &&
                    text.find(scratchFolder().string()) == std::string::npos,
                "no absolute path of the content or the local folders");
        require(text.find("/projects/") == std::string::npos && text.find("/home/") == std::string::npos,
                "no private folder at all");
    }
    require(report.text.find("effects/sparks-broken.json") != std::string::npos,
            "the relative path is there");
    require(report.text.find("/emitters/0/particle/lifetime") != std::string::npos &&
                report.text.find("line 4") != std::string::npos,
            "problems by field with their line:\n" + report.text);
    require(report.json["problems"][0]["stablePath"] == "emitters[spray]/particle/lifetime",
            "and stable path");
    require(report.json["schema"] == "prkos.aether.effect/1" && report.json["seed"] == 4821 &&
                report.json["revisions"]["working"].is_string(),
            "schema, seed and revisions");
}

MM_TEST(sessionRoundTrip) {
    EditorSession s;
    s.contentRoot = "/somewhere/assets";
    s.openDocuments = {"effects/explosion.json", "michelsonMorley/scenes/furnace.scene.json"};
    s.activeDocument = "effects/explosion.json";
    s.workspace = "Lighting";
    s.panels = {{"library", 0.18f, false}, {"timeline", 0.2f, true}};
    s.selection = {{"effect", "emitters[fire]/render"}, {"scene", "obstacles[wall]"}};
    s.timelineStep = 25;
    s.activeDocuments = {"effects/sparks.json", "michelsonMorley/scenes/neutral.scene.json"};
    s.previewMode = "solo";
    s.soloEffect = "sparks";
    s.viewCentreX = 1.25;
    s.viewCentreY = -0.5;
    s.viewZoom = 2.5;
    s.debugChannel = "Transmittance";
    s.previewWidth = 960;
    s.previewHeight = 540;
    s.seedLocked = true;
    s.seed = 7;
    for (int k = 0; k < 25; ++k) {
        noteRecent(s, "effects/e" + std::to_string(k) + ".json");
    }
    noteRecent(s, "effects/e20.json");
    require(s.recentFiles.size() == recentLimit && s.recentFiles.front() == "effects/e20.json",
            "recent files: most recent first, once, at most the limit");
    const std::filesystem::path file = scratchFolder() / "local" / "session.json";
    require(saveSession(s, file).empty(), "written");
    std::vector<std::string> problems;
    const std::optional<EditorSession> back = loadSession(file, &problems);
    require(back && *back == s && problems.empty(), "read back equal");
    Json odd = sessionToJson(s);
    odd["timelineStep"] = "soon";
    odd["unknown"] = 1;
    const EditorSession partial = sessionFromJson(odd, &problems);
    require(partial.timelineStep == 0 && partial.workspace == "Lighting" && problems.size() == 1,
            "a member of the wrong type keeps its default and is listed; unknown members are ignored");
}

MM_TEST(saveWhileSavingRunsAfterIt) {
    Bench b;
    Document& doc = b.open("effects/sparks.json");
    doc.setValue("/emitters/0/rate", 131);
    b.store.save(doc.id());
    doc.setValue("/emitters/0/rate", 132);
    const SaveReport second = b.store.save(doc.id()); // the first is still waiting for the job thread
    require(second.status == SaveReport::Status::Started, "the second save waits: " + second.message);
    b.store.settle();
    require(doc.lastSave()->status == SaveReport::Status::Saved && !doc.flags().conflict,
            "no false conflict: " + doc.lastSave()->message);
    require(b.disk("effects/sparks.json") == doc.text() && !doc.flags().modified,
            "the later text is on disk");
}

MM_TEST(saveAsOntoAnExistingFile) {
    Bench b;
    Document& doc = b.open("effects/sparks.json");
    const std::string ours = doc.text(), theirs = b.disk("effects/lamp.json");
    b.store.saveAs(doc.id(), b.root / "effects/lamp.json");
    b.store.settle();
    require(doc.lastSave()->status == SaveReport::Status::Conflict && b.disk("effects/lamp.json") == theirs,
            "without the user's word the existing file stays");
    require(doc.text() == ours && doc.base().text == ours && !doc.flags().conflict &&
                doc.relativePath() == "effects/sparks.json",
            "and the document is untouched (the other file is not its revision)");
    b.store.saveAs(doc.id(), b.root / "effects/lamp.json", {.replaceExisting = true});
    b.store.settle();
    Json expected = Json::parse(ours);
    expected["id"] = doc.stableId();
    require(doc.lastSave()->status == SaveReport::Status::Saved &&
                Json::parse(b.disk("effects/lamp.json")) == expected && doc.stableId() != "sparks" &&
                doc.text() == b.disk("effects/lamp.json") && b.disk("effects/sparks.json") == ours &&
                doc.relativePath() == "effects/lamp.json",
            "confirmed, it is replaced: " + doc.lastSave()->message);
}

MM_TEST(saveAsKeepsBothEffectsEditable) {
    Bench b;
    Document& doc = b.open("effects/sparks.json");
    const std::string original = doc.text();
    b.store.saveAs(doc.id(), b.root / "effects/variant.json");
    doc.setValue("/emitters/0/rate", 95);
    b.store.settle();
    Document& source = b.open("effects/sparks.json");
    require(source.text() == original && doc.stableId() == "variant" && !source.readOnly() && !doc.readOnly(),
            "the two files have separate ids");
    require(doc.modified() && rateOf(doc) == 95, "a later edit survives the move");
    b.store.save(doc.id());
    b.store.settle();
    require(!doc.modified() && b.disk("effects/variant.json") == doc.text(), "save again");
}

MM_TEST(periodicDraftOfLaterEditsSurvivesTheSave) {
    Bench b;
    Document& doc = b.open("effects/sparks.json");
    doc.setValue("/emitters/0/rate", 141);
    const auto start = DocumentStore::Clock::now();
    b.store.tick(start);
    b.store.save(doc.id());
    doc.setValue("/emitters/0/rate", 142);          // typed while the file is written
    b.store.tick(start + std::chrono::seconds(31)); // its periodic draft is queued behind the save
    b.store.settle();
    const std::vector<Draft> drafts = b.recovery.list();
    require(drafts.size() == 1 && drafts[0].reason == "periodic" && drafts[0].text == doc.text(),
            "the draft of the later edit is kept");

    Draft original;
    original.relativePath = "effects/sparks.json";
    Draft copy = original;
    copy.recoveredCopy = true;
    require(b.recovery.draftPath(copy) != b.recovery.draftPath(original),
            "a recovered copy's periodic draft is its own");
}

MM_TEST(createReadsMembersOfAnyType) {
    Bench b;
    const DocumentId id = b.store.create(
        DocumentKind::Effect,
        std::string(
            R"({"schema": "prkos.aether.effect/1", "id": 3, "emitters": [{"events": [{"effect": 3}]}]})"));
    b.store.settle();
    const Document* doc = b.store.find(id);
    require(doc && doc->json() && doc->json()->value()["id"].is_string(),
            "a template whose id is a number gets a new id instead of ending the program");
}
