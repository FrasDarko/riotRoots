#include "studio/documentStore.hpp"

#include <algorithm>
#include <cctype>

namespace michelsonMorley {
namespace {
const char* builtInEffect = R"({
  "schema": "prkos.aether.effect/1",
  "id": "new-effect",
  "name": "New effect",
  "origin": "michelson-morley",
  "emitters": [
    {"id": "main", "rate": 100,
     "particle": {"lifetime": 0.8, "speed": [6, 14], "directionDeg": -90, "spreadDeg": 75,
                  "acceleration": [0, 9.8], "size": 0.16,
                  "colourOverLife": [[0, [8, 4, 1]], [1, [1, 0.2, 0.05]]]}}
  ]
}
)";

std::string builtInText(DocumentKind kind) {
    if (kind == DocumentKind::Effect) {
        return builtInEffect;
    }
    // Scenes and profiles: the smallest skeleton; their owners' parsers fill the defaults.
    return "{\n  \"schema\": \"" + std::string(schemaOf(kind)) + "\",\n  \"id\": \"new-" +
           std::string(kindName(kind)) + "\",\n  \"name\": \"New " + std::string(kindName(kind)) + "\"\n}\n";
}

/// @return `wanted` made into a valid id: lower case letters, digits, '-', '_', '.', at most 64 characters,
/// starting with a letter or digit (EFFECTS.md, "Ids").
std::string idFrom(std::string_view wanted) {
    std::string id;
    for (char c : wanted) {
        const char l = char(std::tolower(static_cast<unsigned char>(c)));
        if ((l >= 'a' && l <= 'z') || (l >= '0' && l <= '9') || l == '-' || l == '_' || l == '.') {
            id += l;
        } else if (!id.empty() && id.back() != '-') {
            id += '-';
        }
    }
    while (!id.empty() && !std::isalnum(static_cast<unsigned char>(id.front()))) {
        id.erase(id.begin());
    }
    if (id.size() > 56) {
        id.resize(56); // room for a "-NN" suffix within the 64 characters
    }
    return id.empty() ? std::string("item") : id;
}

/// @brief Rewrite references to the document's own id inside it (an effect's events that start itself).
void rewriteSelfReferences(DocumentKind kind, JsonEditor& editor, const std::string& oldId,
                           const std::string& newId) {
    if (kind != DocumentKind::Effect || oldId.empty() || !editor.document()) {
        return;
    }
    const Json root = editor.document()->value();
    if (!root.contains("emitters") || !root["emitters"].is_array()) {
        return;
    }
    for (std::size_t e = 0; e < root["emitters"].size(); ++e) {
        const Json& emitter = root["emitters"][e];
        if (!emitter.is_object() || !emitter.contains("events") || !emitter["events"].is_array()) {
            continue;
        }
        for (std::size_t k = 0; k < emitter["events"].size(); ++k) {
            const Json& event = emitter["events"][k];
            if (event.is_object() && valueOr(event, "effect", std::string()) == oldId) {
                editor.replace("/emitters/" + std::to_string(e) + "/events/" + std::to_string(k) + "/effect",
                               newId);
            }
        }
    }
}

bool validId(std::string_view id) {
    if (id.empty() || id.size() > 64 || !std::isalnum(static_cast<unsigned char>(id.front()))) {
        return false;
    }
    return std::all_of(id.begin(), id.end(), [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.';
    });
}
} // namespace

DocumentStore::DocumentStore(StoreSetup storeSetup) : setup(std::move(storeSetup)) {
    setup.contentRoot = normalPath(setup.contentRoot);
}

DocumentStore::~DocumentStore() {
    *alive = false;
    for (auto& [id, doc] : opened) {
        unwatch(*doc);
    }
}

Document& DocumentStore::add(DocumentKind kind, const std::filesystem::path& file) {
    const DocumentId id = nextId++;
    const std::filesystem::path path = normalPath(file);
    std::unique_ptr<Document> doc(new Document(id, kind, path, contentRelative(path, setup.contentRoot)));
    Document& ref = *doc;
    opened.emplace(id, std::move(doc));
    order.push_back(id);
    return ref;
}

Document* DocumentStore::find(DocumentId id) {
    const auto found = opened.find(id);
    return found == opened.end() ? nullptr : found->second.get();
}

const Document* DocumentStore::find(DocumentId id) const {
    const auto found = opened.find(id);
    return found == opened.end() ? nullptr : found->second.get();
}

Document* DocumentStore::findByPath(const std::filesystem::path& file) {
    const std::filesystem::path path = normalPath(file);
    for (DocumentId id : order) {
        Document* doc = find(id);
        if (doc->file == path && !doc->fromDraft) {
            return doc;
        }
    }
    return nullptr;
}

void DocumentStore::watch(Document& doc) {
    if (!setup.watcher || !doc.watchedFile.empty()) {
        return;
    }
    setup.watcher->watchFile(
        doc.file, doc.baseRevision.exists ? std::optional<ContentHash>(doc.baseRevision.hash) : std::nullopt);
    doc.watchedFile = doc.file;
}

void DocumentStore::unwatch(Document& doc) {
    if (!setup.watcher) {
        return;
    }
    if (!doc.watchedFile.empty()) {
        setup.watcher->unwatchFile(doc.watchedFile);
        doc.watchedFile.clear();
    }
    for (const std::filesystem::path& picture : doc.watchedPictures) {
        setup.watcher->unwatchFile(picture);
    }
    doc.watchedPictures.clear();
}

std::shared_ptr<const std::set<std::string>> DocumentStore::knownEffects() const {
    if (!setup.catalog) {
        return nullptr; // without a library the references cannot be checked: say nothing rather than guess
    }
    auto ids = std::make_shared<std::set<std::string>>(setup.catalog->effectIds());
    for (const auto& [id, doc] : opened) {
        if (doc->documentKind == DocumentKind::Effect && !doc->documentStableId.empty()) {
            ids->insert(doc->documentStableId);
        }
    }
    return ids;
}

std::string DocumentStore::uniqueId(DocumentKind kind, const std::string& wanted) const {
    const std::string base = idFrom(wanted);
    std::set<std::string> taken;
    std::set<std::string> files;
    if (setup.catalog) {
        for (const CatalogEntry& e : setup.catalog->entries()) {
            if (e.kind == kind && !e.isTemplate) {
                taken.insert(e.id);
            }
            files.insert(e.relativePath);
        }
    }
    for (const auto& [id, doc] : opened) {
        if (doc->documentKind == kind) {
            taken.insert(doc->documentStableId);
        }
        files.insert(doc->relative);
    }
    std::string candidate = base;
    for (int n = 2; taken.contains(candidate) ||
                    files.contains(contentRelative(proposedFile(kind, candidate), setup.contentRoot));
         ++n) {
        candidate = base + "-" + std::to_string(n);
    }
    return candidate;
}

std::filesystem::path DocumentStore::proposedFile(DocumentKind kind, const std::string& id) const {
    switch (kind) {
    case DocumentKind::Effect:
        return setup.contentRoot / "effects" / (id + ".json");
    case DocumentKind::Scene:
        return setup.contentRoot / "michelsonMorley" / "scenes" / (id + ".scene.json");
    case DocumentKind::Profile:
        return setup.contentRoot / "michelsonMorley" / "profiles" / (id + ".profile.json");
    }
    return setup.contentRoot / (id + ".json");
}

DocumentId DocumentStore::open(const std::filesystem::path& file) {
    if (Document* already = findByPath(file)) {
        return already->documentId;
    }
    Document& doc = add(kindOfFile(file), file);
    doc.loadingNow = true;
    doc.baseRevision.exists = false;
    const DocumentId id = doc.documentId;
    std::weak_ptr<bool> token = alive;
    setup.jobs->submit("read " + doc.relative, [this, token, id, path = doc.file]() -> JobQueue::Completion {
        auto read = std::make_shared<ReadResult>(readWholeFile(path));
        return [this, token, id, read] {
            if (!token.expired()) {
                loaded(id, std::move(*read), false);
            }
        };
    });
    return id;
}

void DocumentStore::loaded(DocumentId id, ReadResult read, bool asRevert) {
    Document* doc = find(id);
    if (!doc) {
        return; // closed before its text arrived
    }
    if (asRevert) {
        if (!read.ok) {
            report({SaveReport::Status::Failed, id, doc->relative,
                    "Could not revert " + doc->relative + ": " + read.error + ". Your text is kept."});
            return;
        }
        accept(*doc, Revision{std::move(read.bytes), read.hash, true}, true, "Revert to disk");
        return;
    }
    doc->loadingNow = false;
    if (!read.ok) {
        doc->loadFailure = read.error.empty() ? "cannot read the file" : read.error;
        doc->baseRevision = Revision{"", 0, false};
        doc->onDisk = false;
        doc->textChanged();
        doc->edits.clear();
        return;
    }
    doc->baseRevision = Revision{read.bytes, read.hash, true};
    doc->onDisk = true;
    doc->working = std::move(read.bytes);
    doc->textChanged();
    doc->edits.clear();
    accept(*doc, doc->baseRevision, false, {});
    watch(*doc);
}

void DocumentStore::accept(Document& doc, const Revision& disk, bool recordHistory,
                           const std::string& description) {
    doc.baseRevision = disk;
    doc.onDisk = disk.exists;
    doc.deletedOnDisk = false;
    if (doc.working != disk.text) {
        doc.replaceText(description, "", disk.text, recordHistory);
    }
    doc.edits.setSavePoint();
    doc.currentConflict.reset();
    // A schema this build cannot read is decided by what comes from disk (never by an edit, which could
    // otherwise lock the user out of the text being typed).
    std::erase_if(doc.readOnlyList,
                  [](const ReadOnlyReason& r) { return r.cause == ReadOnlyReason::Cause::Schema; });
    if (const std::optional<JsonText> parsed = JsonText::parse(disk.text)) {
        if (std::string why = schemaRefusal(doc.documentKind, parsed->value()); !why.empty()) {
            doc.readOnlyList.push_back({ReadOnlyReason::Cause::Schema, std::move(why), {}});
        }
    }
    if (setup.watcher && !doc.watchedFile.empty()) {
        setup.watcher->acknowledge(doc.file, disk.exists, disk.hash);
    }
}

DocumentId DocumentStore::create(DocumentKind kind, std::optional<std::string> templateText, std::string id) {
    std::string text = templateText ? std::move(*templateText) : builtInText(kind);
    JsonEditor editor(text);
    std::string wanted = id;
    if (wanted.empty() && editor.document()) {
        wanted = valueOr(editor.document()->value(), "id", std::string("new-") + std::string(kindName(kind)));
    }
    const std::string unique = uniqueId(kind, wanted.empty() ? "new-" + std::string(kindName(kind)) : wanted);
    if (editor.ok()) {
        const std::string oldId = valueOr(editor.document()->value(), "id", std::string());
        editor.set("/id", unique);
        rewriteSelfReferences(kind, editor, oldId, unique);
        if (editor.ok()) {
            text = editor.text();
        }
    }
    Document& doc = add(kind, proposedFile(kind, unique));
    doc.baseRevision = Revision{"", 0, false};
    doc.onDisk = false;
    doc.working = std::move(text);
    doc.textChanged();
    doc.edits.clear();
    watch(doc);
    return doc.documentId;
}

DocumentId DocumentStore::duplicate(DocumentId source) {
    const Document* original = find(source);
    if (!original || !original->json()) {
        return 0;
    }
    const std::string oldId = original->documentStableId;
    const std::string stem = original->file.stem().string();
    const std::string newId = uniqueId(original->documentKind, (oldId.empty() ? stem : oldId) + "-copy");
    JsonEditor editor(original->working);
    editor.set("/id", newId);
    const Json& root = original->json()->value();
    if (root.contains("name") && root["name"].is_string()) {
        editor.set("/name", root["name"].get<std::string>() + " copy");
    }
    rewriteSelfReferences(original->documentKind, editor, oldId, newId);
    if (!editor.ok()) {
        return 0;
    }
    const DocumentKind kind = original->documentKind;
    Document& doc = add(kind, proposedFile(kind, newId));
    doc.baseRevision = Revision{"", 0, false};
    doc.onDisk = false;
    doc.working = editor.text();
    doc.textChanged();
    doc.edits.clear();
    watch(doc);
    return doc.documentId;
}

DocumentId DocumentStore::openDraft(const Draft& draft) {
    if (draft.relativePath.empty() || draft.relativePath.front() == '<') {
        return 0; // a draft of a file outside the content: open its copy in an editor instead
    }
    Document& doc = add(draft.kind, setup.contentRoot / draft.relativePath);
    doc.fromDraft = true;
    doc.baseRevision = draft.base;
    doc.onDisk = draft.base.exists;
    doc.working = draft.text;
    doc.textChanged();
    doc.edits.clear();
    doc.edits.clearSavePoint();
    watch(doc);
    // Compare with what is on disk now: a moved-on disk becomes the usual conflict with its diff.
    const DocumentId id = doc.documentId;
    std::weak_ptr<bool> token = alive;
    setup.jobs->submit(
        "compare draft of " + doc.relative, [this, token, id, path = doc.file]() -> JobQueue::Completion {
            auto read = std::make_shared<ReadResult>(readWholeFile(path));
            return [this, token, id, read] {
                Document* copy = token.expired() ? nullptr : find(id);
                if (copy && (read->ok || !read->exists)) {
                    external(*copy, Revision{read->bytes, read->ok ? read->hash : 0, read->exists});
                }
            };
        });
    return id;
}

bool DocumentStore::close(DocumentId id) {
    const auto found = opened.find(id);
    if (found == opened.end()) {
        return false;
    }
    unwatch(*found->second);
    found->second->validationGeneration->advance(); // a validation still out returns early
    if (found->second->active()) {
        ++activeChanges;
    }
    opened.erase(found);
    order.erase(std::remove(order.begin(), order.end(), id), order.end());
    return true;
}

void DocumentStore::validate(Document& doc) {
    const std::uint64_t generation = doc.validationGeneration->advance();
    doc.currentCandidate = Document::Candidate{generation, doc.workingHash, doc.resources};
    doc.validatingNow = true;
    ValidationInputs inputs;
    inputs.sourceName = doc.relative;
    inputs.images = setup.images;
    inputs.knownEffects = knownEffects();
    if (const auto found = validators.find(doc.documentKind); found != validators.end()) {
        inputs.extra = found->second;
    }
    auto text = std::make_shared<const std::string>(doc.working);
    std::weak_ptr<bool> token = alive;
    setup.jobs->submit("validate " + doc.relative,
                       [this, token, id = doc.documentId, kind = doc.documentKind, text,
                        inputs = std::move(inputs), generations = doc.validationGeneration, generation,
                        stamp = doc.resources]() -> JobQueue::Completion {
                           if (!generations->isCurrent(generation)) {
                               return {}; // superseded before it started: no work, no result
                           }
                           auto result = std::make_shared<Validation>(validateText(kind, *text, inputs));
                           result->generation = generation;
                           result->resourceStamp = stamp;
                           return [this, token, id, result, text] {
                               if (!token.expired()) {
                                   validated(id, std::move(*result), *text);
                               }
                           };
                       });
}

void DocumentStore::validated(DocumentId id, Validation result, std::string text) {
    Document* doc = find(id);
    if (!doc || !doc->currentCandidate || doc->currentCandidate->generation != result.generation) {
        return; // closed, or a newer candidate is out: a stale result is never shown as current
    }
    doc->validatingNow = false;
    if (doc->documentKind == DocumentKind::Effect) {
        if (result.ok() && result.definition) {
            ActiveRevision active{result.definition, std::move(text), result.hash, ++doc->activeSerials,
                                  result.resourceStamp};
            if (locked) {
                doc->preparedRevision = std::move(active);
            } else {
                doc->activeRevision = std::move(active);
                ++activeChanges;
            }
            doc->refusedRevision.reset();
        } else {
            doc->refusedRevision = result;
        }
    }
    // Watch the pictures this revision uses, so a repainted atlas refreshes the preview.
    if (setup.watcher) {
        std::vector<std::filesystem::path> pictures;
        for (const std::string& file : result.files) {
            pictures.push_back(normalPath(setup.contentRoot / file));
        }
        for (const std::filesystem::path& old : doc->watchedPictures) {
            if (std::find(pictures.begin(), pictures.end(), old) == pictures.end()) {
                setup.watcher->unwatchFile(old);
            }
        }
        for (const std::filesystem::path& picture : pictures) {
            if (std::find(doc->watchedPictures.begin(), doc->watchedPictures.end(), picture) ==
                doc->watchedPictures.end()) {
                setup.watcher->watchFile(picture, std::nullopt, false);
            }
        }
        doc->watchedPictures = std::move(pictures);
    }
    doc->lastValidation = std::move(result);
}

void DocumentStore::refreshReadOnly() {
    for (const auto& [id, doc] : opened) {
        std::erase_if(doc->readOnlyList,
                      [](const ReadOnlyReason& r) { return r.cause == ReadOnlyReason::Cause::DuplicateId; });
        if (doc->documentStableId.empty() || doc->loadingNow) {
            continue;
        }
        std::vector<std::string> others;
        const auto addOther = [&](const std::string& path) {
            if (path != doc->relative && std::find(others.begin(), others.end(), path) == others.end()) {
                others.push_back(path);
            }
        };
        for (const auto& [otherId, other] : opened) {
            if (other.get() != doc.get() && other->documentKind == doc->documentKind &&
                other->documentStableId == doc->documentStableId && !other->loadingNow) {
                addOther(other->relative);
            }
        }
        if (setup.catalog) {
            for (const CatalogEntry& e : setup.catalog->entries()) {
                if (e.isTemplate || e.kind != doc->documentKind || e.id != doc->documentStableId) {
                    continue;
                }
                // A file that is open counts with its working id (handled above), not with its id on disk.
                const bool openHere = std::any_of(opened.begin(), opened.end(), [&](const auto& item) {
                    return item.second->relative == e.relativePath;
                });
                if (!openHere) {
                    addOther(e.relativePath);
                }
            }
        }
        if (!others.empty()) {
            std::string list;
            for (const std::string& path : others) {
                list += (list.empty() ? "" : ", ") + path;
            }
            doc->readOnlyList.push_back(
                {ReadOnlyReason::Cause::DuplicateId,
                 "id \"" + doc->documentStableId + "\" is also used by " + list +
                     ": both are read only until one of them gets another id (Change Id)",
                 others});
        }
    }
}

EditOutcome DocumentStore::changeId(DocumentId id, const std::string& newId) {
    Document* doc = find(id);
    if (!doc) {
        return {false, "no such document"};
    }
    if (!validId(newId)) {
        return {false,
                "\"" + newId + "\" is not an id: lower case letters, digits, '-', '_', '.', at most 64"};
    }
    if (doc->historyLocked()) {
        return {false, doc->loadingNow ? "the document is still being read"
                                       : "read only: " + doc->readOnlyList.front().text};
    }
    JsonEditor editor(doc->working);
    const std::string oldId = doc->documentStableId;
    editor.set("/id", newId);
    rewriteSelfReferences(doc->documentKind, editor, oldId, newId);
    if (!editor.ok()) {
        return {false, editor.error()};
    }
    doc->replaceText("Change id to " + newId, "id", editor.text(), true);
    refreshReadOnly();
    return {true, {}};
}

void DocumentStore::writeDraft(const Document& doc, const std::string& reason,
                               std::filesystem::path* written) {
    if (!setup.recovery) {
        return;
    }
    Draft draft;
    draft.kind = doc.documentKind;
    draft.relativePath = doc.relative;
    draft.reason = reason;
    draft.base = doc.baseRevision;
    draft.text = doc.working;
    draft.recoveredCopy = doc.fromDraft;
    if (written) {
        *written = setup.recovery->draftPath(draft);
    }
    const Recovery* recovery = setup.recovery;
    setup.jobs->submit(
        "draft of " + doc.relative, [recovery, draft = std::move(draft)]() mutable -> JobQueue::Completion {
            recovery->write(
                draft); // a failed draft is not worth an interruption: the working copy is still open
            return {};
        });
}

void DocumentStore::report(SaveReport r) {
    reports.push_back(std::move(r));
}

std::vector<SaveReport> DocumentStore::takeReports() {
    std::vector<SaveReport> out;
    out.swap(reports);
    return out;
}

SaveReport DocumentStore::save(DocumentId id, SaveOptions options) {
    Document* doc = find(id);
    if (!doc) {
        return {SaveReport::Status::Refused, id, {}, "No such document."};
    }
    const auto refuse = [&](std::string why) {
        SaveReport r{SaveReport::Status::Refused, id, doc->relative,
                     doc->relative + " was not saved: " + why};
        doc->lastSaveReport = r;
        return r;
    };
    if (doc->loadingNow) {
        return refuse("it is still being read.");
    }
    if (doc->readOnly()) {
        return refuse("read only: " + doc->readOnlyList.front().text);
    }
    if (doc->edits.live()) {
        doc->commitLive();
    }
    if (!doc->json()) {
        return refuse("the text is not JSON (" + doc->jsonError()->text() + ")" +
                      (doc->documentKind == DocumentKind::Effect ? "; Save Draft keeps it locally." : "."));
    }
    if (!doc->savesInFlight.empty()) {
        // The save being written changes the disk this one would check against: it runs after that one.
        queuedSaves[id] = options;
        SaveReport r{SaveReport::Status::Started, id, doc->relative,
                     doc->relative + " is saved again when the save in progress ends."};
        doc->lastSaveReport = r;
        return r;
    }
    std::optional<ContentHash> expected =
        doc->onDisk ? std::optional<ContentHash>(doc->baseRevision.hash) : std::nullopt;
    SaveSnapshot snapshot{doc->working, doc->workingHash, doc->edits.state(), doc->file, doc->relative, false,
                          false};
    if (doc->currentConflict) {
        if (!doc->currentConflict->keptLocal) {
            return refuse(
                "the file changed on disk: choose Keep Local, Load External or Save Local Copy first.");
        }
        if (!options.overwriteExternal) {
            return refuse("the file on disk has an external revision you kept your text over; confirm "
                          "overwriting it.");
        }
        const Revision& theirs = doc->currentConflict->external;
        expected = theirs.exists ? std::optional<ContentHash>(theirs.hash) : std::nullopt;
        snapshot.clearsConflict = true;
    }
    return startSave(*doc, std::move(snapshot), expected, false);
}

SaveReport DocumentStore::saveAs(DocumentId id, const std::filesystem::path& file, SaveOptions options) {
    Document* doc = find(id);
    if (!doc) {
        return {SaveReport::Status::Refused, id, {}, "No such document."};
    }
    const std::filesystem::path target = normalPath(file);
    const std::string relative = contentRelative(target, setup.contentRoot);
    const auto refuse = [&](std::string why) {
        SaveReport r{SaveReport::Status::Refused, id, doc->relative,
                     doc->relative + " was not saved as " + relative + ": " + why};
        doc->lastSaveReport = r;
        return r;
    };
    if (doc->loadingNow) {
        return refuse("it is still being read.");
    }
    if (doc->readOnly()) {
        return refuse("read only: " + doc->readOnlyList.front().text);
    }
    if (!insideContent(target, setup.contentRoot)) {
        return refuse(
            "documents are saved below the content root, so that the paths inside them stay relative.");
    }
    if (target == doc->file) {
        return save(id, options);
    }
    if (Document* other = findByPath(target); other && other != doc) {
        return refuse("that file is open in another tab.");
    }
    if (!doc->savesInFlight.empty()) {
        return refuse("a save of it is still being written; try again when it ends.");
    }
    if (doc->edits.live()) {
        doc->commitLive();
    }
    if (!doc->json()) {
        return refuse("the text is not JSON (" + doc->jsonError()->text() + ").");
    }
    SaveSnapshot snapshot{doc->working, doc->workingHash, doc->edits.state(), target, relative, true, true};
    // The original stays in the catalog. Only change the tab's identity after a successful write.
    if (doc->onDisk && doc->documentKind == DocumentKind::Effect && !doc->documentStableId.empty()) {
        const Json base = Json::parse(doc->baseRevision.text, nullptr, false);
        if (base.is_object() && valueOr(base, "id", std::string()) == doc->documentStableId) {
            snapshot.sourceId = doc->documentStableId;
            snapshot.copyId = uniqueId(doc->documentKind, target.stem().string());
            JsonEditor copy(snapshot.text);
            copy.set("/id", snapshot.copyId);
            rewriteSelfReferences(doc->documentKind, copy, snapshot.sourceId, snapshot.copyId);
            if (!copy.ok()) {
                return refuse(copy.error());
            }
            snapshot.text = copy.text();
            snapshot.hash = contentHash(snapshot.text);
        }
    }
    return startSave(*doc, std::move(snapshot), std::nullopt, options.replaceExisting);
}

SaveReport DocumentStore::startSave(Document& doc, SaveSnapshot snapshot, std::optional<ContentHash> expected,
                                    bool replaceExisting) {
    doc.savesInFlight.insert(snapshot.hash);
    SaveReport started{SaveReport::Status::Started, doc.documentId, snapshot.relative,
                       "Saving " + snapshot.relative};
    doc.lastSaveReport = started;
    ValidationInputs inputs;
    inputs.sourceName = snapshot.relative;
    inputs.images = setup.images;
    inputs.knownEffects = knownEffects();
    const DocumentKind kind = doc.documentKind;
    std::weak_ptr<bool> token = alive;
    auto shared = std::make_shared<const SaveSnapshot>(std::move(snapshot));
    setup.jobs->submit(
        "save " + shared->relative,
        [this, token, id = doc.documentId, kind, shared, expected, replaceExisting,
         inputs = std::move(inputs)]() -> JobQueue::Completion {
            auto outcome = std::make_shared<SaveOutcome>();
            const SaveSnapshot& s = *shared;
            if (kind == DocumentKind::Effect) {
                const Validation v = validateText(kind, s.text, inputs);
                if (!v.ok()) {
                    outcome->status = SaveReport::Status::Refused;
                    outcome->message =
                        s.relative + " was not saved: " + std::to_string(v.errors()) +
                        (v.errors() == 1 ? " error" : " errors") + " (" + v.problems.front().message +
                        "). Fix them or use Save Draft: a broken effect never replaces a valid one.";
                }
            }
            if (outcome->status != SaveReport::Status::Refused) {
                std::optional<ContentHash> want = expected;
                if (replaceExisting) {
                    const ReadResult current = readWholeFile(s.file);
                    want = current.ok ? std::optional<ContentHash>(current.hash) : std::nullopt;
                }
                const WriteResult written = replaceFile(s.file, s.text, want);
                if (written.status == WriteStatus::Written) {
                    outcome->status = SaveReport::Status::Saved;
                    outcome->message = "Saved " + s.relative;
                } else if (written.status == WriteStatus::Conflict) {
                    const ReadResult disk = readWholeFile(s.file);
                    outcome->status = SaveReport::Status::Conflict;
                    outcome->disk = Revision{disk.bytes, disk.ok ? disk.hash : 0, disk.exists};
                    outcome->message = s.relative + " was not saved: " + written.error +
                                       ". Your text is kept; compare it with the disk and choose.";
                } else {
                    outcome->status = SaveReport::Status::Failed;
                    outcome->message = s.relative + " was not saved: " + written.error +
                                       ". The file on disk and your text are both unchanged.";
                }
            }
            return [this, token, id, shared, outcome] {
                if (!token.expired()) {
                    saved(id, *shared, *outcome);
                }
            };
        });
    return started;
}

void DocumentStore::saved(DocumentId id, const SaveSnapshot& snapshot, const SaveOutcome& outcome) {
    const SaveReport r{outcome.status, id, snapshot.relative, outcome.message};
    report(r);
    Document* doc = find(id);
    if (!doc) {
        queuedSaves.erase(id);
        return; // closed while saving: the file was written (or not); nothing of the document is left to
                // update
    }
    struct RunQueued { // after this save is taken in, the one that waited for it starts (or is dropped)
        DocumentStore& store;
        DocumentId id;
        bool go;
        ~RunQueued() {
            const auto found = store.queuedSaves.find(id);
            if (found == store.queuedSaves.end()) {
                return;
            }
            const SaveOptions options = found->second;
            store.queuedSaves.erase(found);
            const Document* d = store.find(id);
            if (go && d && d->modified() && d->savesInFlight.empty()) {
                const SaveReport next = store.save(id, options);
                if (next.status != SaveReport::Status::Started) {
                    store.report(next);
                }
            }
        }
    } runQueued{*this, id, outcome.status == SaveReport::Status::Saved};
    doc->savesInFlight.erase(snapshot.hash);
    doc->lastSaveReport = r;
    if (outcome.status == SaveReport::Status::Saved) {
        if (snapshot.moving) {
            unwatch(*doc);
            doc->file = snapshot.file;
            doc->relative = snapshot.relative;
        }
        doc->baseRevision = Revision{snapshot.text, snapshot.hash, true};
        doc->onDisk = true;
        doc->deletedOnDisk = false;
        if (snapshot.copyId.empty()) {
            doc->edits.setSavePoint(snapshot.state);
        } else {
            // Apply the rename to the latest working text, preserving edits made during the write.
            if (doc->documentStableId == snapshot.sourceId) {
                changeId(id, snapshot.copyId);
            }
            if (doc->workingHash == snapshot.hash) {
                doc->edits.setSavePoint();
            } else {
                doc->edits.clearSavePoint();
            }
        }
        doc->currentConflict.reset();
        if (snapshot.moving) {
            watch(*doc);
        } else if (setup.watcher) {
            setup.watcher->acknowledge(doc->file, true, snapshot.hash);
        }
        // Another tab on the same file (a recovered copy beside its original) hears of the write as an
        // external change: the watcher was told it is ours and reports nothing.
        for (DocumentId otherId : order) {
            Document* other = find(otherId);
            if (otherId != id && other && other->file == doc->file) {
                external(*other, Revision{snapshot.text, snapshot.hash, true});
            }
        }
        // The periodic draft goes only when the text saved is still the working text: a draft of edits made
        // while the file was written is the only copy of them.
        if (setup.recovery && doc->workingHash == snapshot.hash) {
            const Recovery* recovery = setup.recovery;
            setup.jobs->submit("remove stale draft",
                               [recovery, relative = snapshot.relative,
                                recovered = doc->fromDraft]() -> JobQueue::Completion {
                                   recovery->removeStale(relative, recovered);
                                   return {};
                               });
        }
    } else if (outcome.status == SaveReport::Status::Conflict && snapshot.moving) {
        // Save As found the target changed or created since it was chosen: that file is not this document's
        // revision, so nothing of the document changes; the report says what happened.
    } else if (outcome.status == SaveReport::Status::Conflict) {
        external(*doc, outcome.disk);
        if (!doc->currentConflict && outcome.disk.exists) {
            // The disk differed from the base but holds no local edits' rival (e.g. the same text): nothing
            // lost.
            doc->lastSaveReport->message += " The disk version was taken as the base.";
        }
    }
}

SaveReport DocumentStore::saveDraft(DocumentId id) {
    Document* doc = find(id);
    if (!doc) {
        return {SaveReport::Status::Refused, id, {}, "No such document."};
    }
    if (!setup.recovery) {
        return {SaveReport::Status::Refused, id, doc->relative, "No local drafts folder is set up."};
    }
    std::filesystem::path written;
    writeDraft(*doc, "draft", &written);
    SaveReport r{SaveReport::Status::Saved, id, doc->relative,
                 "Saved a draft of " + doc->relative +
                     " in the local drafts (the file in the content is unchanged)."};
    doc->lastSaveReport = r;
    report(r);
    return r;
}

std::vector<SaveReport> DocumentStore::saveAll() {
    std::vector<Document*> due;
    for (DocumentId id : order) {
        Document* doc = find(id);
        if (!doc->loadingNow && doc->modified()) {
            due.push_back(doc);
        }
    }
    // Effects first (new ones before existing ones), then profiles, then the scenes that may use them: the
    // job queue runs saves in this order.
    const auto rank = [](const Document* d) {
        if (d->documentKind == DocumentKind::Effect) {
            return d->onDisk ? 1 : 0;
        }
        return d->documentKind == DocumentKind::Profile ? 2 : 3;
    };
    std::stable_sort(due.begin(), due.end(),
                     [&](const Document* a, const Document* b) { return rank(a) < rank(b); });
    std::vector<SaveReport> started;
    for (Document* doc : due) {
        started.push_back(save(doc->documentId));
    }
    return started;
}

void DocumentStore::revert(DocumentId id) {
    Document* doc = find(id);
    if (!doc || doc->loadingNow) {
        return;
    }
    std::weak_ptr<bool> token = alive;
    setup.jobs->submit("revert " + doc->relative,
                       [this, token, id, path = doc->file]() -> JobQueue::Completion {
                           auto read = std::make_shared<ReadResult>(readWholeFile(path));
                           return [this, token, id, read] {
                               if (!token.expired()) {
                                   loaded(id, std::move(*read), true);
                               }
                           };
                       });
}

void DocumentStore::fileEvents(std::span<const FileEvent> events) {
    for (const FileEvent& event : events) {
        const std::string relative = contentRelative(event.path, setup.contentRoot);
        for (DocumentId id : order) {
            Document* doc = find(id);
            if (doc->loadingNow) {
                continue; // its read gives the newest text anyway
            }
            if (doc->file == event.path) {
                if (event.exists && !event.contentKept) {
                    continue;
                }
                external(*doc, revisionOf(event));
                continue;
            }
            // A picture of this effect changed: its working text stays; the preview must re-read it.
            const bool uses = std::find(doc->watchedPictures.begin(), doc->watchedPictures.end(),
                                        event.path) != doc->watchedPictures.end() ||
                              (doc->lastValidation &&
                               std::find(doc->lastValidation->files.begin(), doc->lastValidation->files.end(),
                                         relative) != doc->lastValidation->files.end());
            if (uses) {
                if (std::find(doc->refreshList.begin(), doc->refreshList.end(), relative) ==
                    doc->refreshList.end()) {
                    doc->refreshList.push_back(relative);
                }
                ++doc->resources; // validated again: the picture's size may have changed
            }
        }
    }
}

void DocumentStore::external(Document& doc, const Revision& disk) {
    switch (decideReload(doc.baseRevision, doc.working, doc.savesInFlight, disk)) {
    case ReloadDecision::Nothing:
        if (doc.currentConflict && disk.exists && disk.hash == doc.baseRevision.hash) {
            doc.currentConflict.reset(); // the external change was undone on disk
        }
        if (disk.exists) {
            doc.deletedOnDisk = false;
        }
        return;
    case ReloadDecision::SameAsLocal:
        doc.baseRevision = disk;
        doc.onDisk = true;
        doc.deletedOnDisk = false;
        doc.edits.setSavePoint();
        doc.currentConflict.reset();
        if (setup.watcher && !doc.watchedFile.empty()) {
            setup.watcher->acknowledge(doc.file, true, disk.hash);
        }
        return;
    case ReloadDecision::Adopt:
        accept(doc, disk, true, "Reload from disk");
        return;
    case ReloadDecision::Conflict: {
        Conflict conflict = makeConflict(doc.baseRevision, doc.working, disk);
        writeDraft(doc, "conflict", &conflict.draft);
        doc.currentConflict = std::move(conflict);
        return;
    }
    case ReloadDecision::Deleted: {
        doc.deletedOnDisk = true;
        Conflict conflict = makeConflict(doc.baseRevision, doc.working, disk);
        if (doc.working != doc.baseRevision.text) {
            writeDraft(doc, "conflict", &conflict.draft);
        }
        doc.currentConflict = std::move(conflict);
        return;
    }
    }
}

ResolveResult DocumentStore::resolve(DocumentId id, ConflictAction action) {
    Document* doc = find(id);
    if (!doc || !doc->currentConflict) {
        return {false, "There is no conflict to resolve.", {}};
    }
    Conflict& conflict = *doc->currentConflict;
    switch (action) {
    case ConflictAction::KeepLocal:
        conflict.keptLocal = true;
        return {true, "Your text stays. Saving asks before it overwrites the external revision.", {}};
    case ConflictAction::LoadExternal: {
        if (!conflict.external.exists) {
            return {false,
                    "The file was deleted on disk: there is no external text to load. Close the document, or "
                    "keep "
                    "your text and save it again.",
                    {}};
        }
        std::filesystem::path written;
        writeDraft(*doc, "load-external", &written);
        const Revision theirs = conflict.external;
        accept(*doc, theirs, true, "Load external version");
        return {true,
                "Loaded the external version. Undo brings your text back; a recovery draft keeps it too.",
                written};
    }
    case ConflictAction::SaveLocalCopy: {
        if (!setup.recovery) {
            return {false, "No local folder for copies is set up.", {}};
        }
        const std::filesystem::path file = setup.recovery->copyPath(doc->relative, doc->working);
        const Recovery* recovery = setup.recovery;
        setup.jobs->submit(
            "local copy of " + doc->relative,
            [recovery, relative = doc->relative, text = doc->working]() -> JobQueue::Completion {
                recovery->writeCopy(relative, text);
                return {};
            });
        return {true,
                "Saved a copy of your text in the local folder (outside the content); the conflict stays.",
                file};
    }
    case ConflictAction::Compare:
        if (!conflict.diffAvailable) {
            return {true, "One of the texts is not JSON: compare them as text.", {}};
        }
        return {true,
                std::to_string(conflict.diff.changes.size()) + " differences, " +
                    std::to_string(conflict.diff.conflicts()) + " in conflict.",
                {}};
    }
    return {false, "Unknown action.", {}};
}

void DocumentStore::resourcesRefreshed(DocumentId id) {
    if (Document* doc = find(id)) {
        doc->refreshList.clear();
    }
}

void DocumentStore::setApplyLocked(bool lock) {
    locked = lock;
    if (locked) {
        return;
    }
    for (const auto& [id, doc] : opened) {
        if (doc->preparedRevision) {
            doc->activeRevision = std::move(doc->preparedRevision);
            doc->preparedRevision.reset();
            ++activeChanges;
        }
    }
}

void DocumentStore::setValidator(DocumentKind kind, ExtraValidator validator) {
    validators[kind] = std::move(validator);
}

void DocumentStore::tick(Clock::time_point now) {
    setup.jobs->drain();
    refreshReadOnly();
    for (DocumentId id : order) {
        Document& doc = *find(id);
        if (doc.loadingNow) {
            continue;
        }
        const bool current = doc.currentCandidate && doc.currentCandidate->hash == doc.workingHash &&
                             doc.currentCandidate->resourceStamp == doc.resources;
        if (!current) {
            validate(doc);
        }
    }
    if (!setup.recovery) {
        return;
    }
    if (!lastAutosave) {
        lastAutosave = now;
        return;
    }
    if (now - *lastAutosave < setup.autosaveEvery) {
        return;
    }
    lastAutosave = now;
    for (DocumentId id : order) {
        Document& doc = *find(id);
        if (!doc.loadingNow && doc.modified() && doc.workingHash != doc.lastDraftHash) {
            writeDraft(doc, "periodic");
            doc.lastDraftHash = doc.workingHash;
        }
    }
}

std::size_t DocumentStore::draftModified() {
    std::size_t queued = 0;
    for (DocumentId id : order) {
        Document& doc = *find(id);
        if (!doc.loadingNow && doc.modified()) {
            writeDraft(doc, "periodic");
            doc.lastDraftHash = doc.workingHash;
            ++queued;
        }
    }
    return queued;
}

void DocumentStore::settle() {
    for (int round = 0; round < 1000; ++round) {
        setup.jobs->waitIdle();
        tick();
        if (setup.jobs->idle()) {
            return;
        }
    }
}
} // namespace michelsonMorley
