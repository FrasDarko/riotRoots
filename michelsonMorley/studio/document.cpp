#include "studio/document.hpp"

#include <algorithm>
#include <charconv>

namespace michelsonMorley {
std::size_t Validation::errors() const {
    return std::size_t(
        std::count_if(problems.begin(), problems.end(), [](const Problem& p) { return p.blocking; }));
}

std::size_t Validation::warnings() const {
    return problems.size() - errors();
}

namespace {
Problem problemAt(const JsonText* doc, std::string pointer, std::string received, std::string expected,
                  std::string message, bool blocking = true) {
    Problem p;
    p.pointer = std::move(pointer);
    if (doc) {
        p.stablePath = stablePathOf(doc->value(), p.pointer);
        p.position = doc->positionOf(p.pointer);
    }
    p.received = std::move(received);
    p.expected = std::move(expected);
    p.message = std::move(message);
    p.blocking = blocking;
    return p;
}

/// @return The version number after the last '/' of a schema string, or -1.
int schemaVersion(std::string_view schema) {
    const std::size_t slash = schema.rfind('/');
    if (slash == std::string_view::npos) {
        return -1;
    }
    int version = -1;
    const auto r = std::from_chars(schema.data() + slash + 1, schema.data() + schema.size(), version);
    return r.ec == std::errc{} && r.ptr == schema.data() + schema.size() ? version : -1;
}

void addUnique(std::vector<std::string>& list, const std::string& value) {
    if (!value.empty() && std::find(list.begin(), list.end(), value) == list.end()) {
        list.push_back(value);
    }
}
} // namespace

std::string schemaRefusal(DocumentKind kind, const Json& document) {
    if (!document.is_object()) {
        return {};
    }
    const auto found = document.find("schema");
    if (found == document.end() || !found->is_string()) {
        return {};
    }
    const std::string& schema = found->get_ref<const std::string&>();
    const std::string_view ours = schemaOf(kind);
    if (schema == ours) {
        return {};
    }
    const std::string_view family = ours.substr(0, ours.rfind('/') + 1);
    const std::string noMigration =
        kind == DocumentKind::Effect
            ? "no migration exists (Aether reads only its own version and refuses every other one)"
            : "no migration exists";
    if (schema.compare(0, family.size(), family) == 0) {
        const int theirs = schemaVersion(schema);
        const int mine = schemaVersion(ours);
        return "schema \"" + schema + "\" is " + (theirs > mine ? "newer" : "older") +
               " than the one this build reads (\"" + std::string(ours) + "\"): opened read only, " +
               noMigration + ".";
    }
    return "schema \"" + schema + "\" is not a " + std::string(kindName(kind)) +
           " schema this build reads (\"" + std::string(ours) + "\"): opened read only, " + noMigration + ".";
}

std::vector<std::string> effectFiles(const Json& effect) {
    std::vector<std::string> files;
    const auto textures = effect.find("textures");
    if (textures == effect.end() || !textures->is_array()) {
        return files;
    }
    for (const Json& texture : *textures) {
        if (!texture.is_object()) {
            continue;
        }
        for (const char* key : {"path", "emission", "density", "occlusion"}) {
            const auto found = texture.find(key);
            if (found != texture.end() && found->is_string()) {
                addUnique(files, found->get<std::string>());
            }
        }
    }
    return files;
}

std::vector<std::string> referencedEffects(DocumentKind kind, const Json& document) {
    std::vector<std::string> ids;
    if (!document.is_object()) {
        return ids;
    }
    if (kind == DocumentKind::Effect) {
        const auto emitters = document.find("emitters");
        if (emitters == document.end() || !emitters->is_array()) {
            return ids;
        }
        for (const Json& emitter : *emitters) {
            const auto events = emitter.is_object() ? emitter.find("events") : emitter.end();
            if (!emitter.is_object() || events == emitter.end() || !events->is_array()) {
                continue;
            }
            for (const Json& event : *events) {
                if (event.is_object() && event.contains("effect") && event["effect"].is_string()) {
                    addUnique(ids, event["effect"].get<std::string>());
                }
            }
        }
    } else if (kind == DocumentKind::Scene) {
        // Preview scenes name the effects of their instances by id (studio/previewScene.hpp, B1).
        const auto instances = document.find("instances");
        if (instances == document.end() || !instances->is_array()) {
            return ids;
        }
        for (const Json& instance : *instances) {
            if (instance.is_object() && instance.contains("effect") && instance["effect"].is_string()) {
                addUnique(ids, instance["effect"].get<std::string>());
            }
        }
    }
    return ids;
}

Validation validateText(DocumentKind kind, std::string_view text, const ValidationInputs& inputs) {
    Validation v;
    v.hash = contentHash(text);
    JsonError error;
    const std::optional<JsonText> doc = JsonText::parse(std::string(text), &error);
    if (!doc) {
        Problem p;
        p.received = "text that is not JSON";
        p.expected = "valid JSON";
        p.message = inputs.sourceName + ": not JSON at " + error.text();
        p.position = error.position;
        v.problems.push_back(std::move(p));
        return v;
    }
    const Json& root = doc->value();
    if (!root.is_object()) {
        v.problems.push_back(problemAt(&*doc, "", compactJson(root).substr(0, 40), "a JSON object",
                                       inputs.sourceName + ": the document must be a JSON object"));
        return v;
    }
    if (const std::string why = schemaRefusal(kind, root); !why.empty()) {
        v.problems.push_back(problemAt(&*doc, "/schema", compactJson(root["schema"]),
                                       "\"" + std::string(schemaOf(kind)) + "\"",
                                       inputs.sourceName + ": " + why));
        return v;
    }
    v.effects = referencedEffects(kind, root);
    if (kind == DocumentKind::Effect) {
        v.files = effectFiles(root);
        const prkos::aether::ParseResult parsed =
            prkos::aether::parseEffect(text, inputs.sourceName, inputs.images);
        for (const prkos::aether::Problem& p : parsed.problems) {
            v.problems.push_back(problemAt(&*doc, p.path, p.received, p.expected, p.text()));
        }
        v.unchecked = parsed.unchecked;
        for (const std::string& unchecked : parsed.unchecked) {
            v.problems.push_back(problemAt(&*doc, "/textures", "", "",
                                           "not checked without a picture probe: " + unchecked, false));
        }
        v.definition = parsed.definition;
        // An event may start only an effect the library knows (EffectLibrary::stage refuses others).
        if (inputs.knownEffects && root.contains("emitters") && root["emitters"].is_array()) {
            const Json& emitters = root["emitters"];
            for (std::size_t e = 0; e < emitters.size(); ++e) {
                if (!emitters[e].is_object() || !emitters[e].contains("events") ||
                    !emitters[e]["events"].is_array()) {
                    continue;
                }
                const Json& events = emitters[e]["events"];
                for (std::size_t k = 0; k < events.size(); ++k) {
                    if (!events[k].is_object() || !events[k].contains("effect") ||
                        !events[k]["effect"].is_string()) {
                        continue;
                    }
                    const std::string target = events[k]["effect"].get<std::string>();
                    if (inputs.knownEffects->contains(target)) {
                        continue;
                    }
                    const std::string pointer =
                        "/emitters/" + std::to_string(e) + "/events/" + std::to_string(k) + "/effect";
                    const std::string id = root.contains("id") && root["id"].is_string()
                                               ? root["id"].get<std::string>()
                                               : inputs.sourceName;
                    v.problems.push_back(problemAt(&*doc, pointer, "\"" + target + "\"",
                                                   "the id of an effect in the library",
                                                   id + " " + pointer + ": got \"" + target +
                                                       "\", expected the id of an effect in the library"));
                    v.definition = nullptr;
                }
            }
        }
    } else {
        if (!root.contains("schema")) {
            v.problems.push_back(problemAt(
                &*doc, "/schema", "nothing", "\"" + std::string(schemaOf(kind)) + "\"",
                inputs.sourceName + " /schema: missing, expected \"" + std::string(schemaOf(kind)) + "\""));
        }
        if (inputs.extra) {
            for (Problem p : inputs.extra(*doc)) {
                if (p.stablePath.empty()) {
                    p.stablePath = stablePathOf(root, p.pointer);
                }
                if (p.position.line == 1 && p.position.column == 1) {
                    p.position = doc->positionOf(p.pointer);
                }
                v.problems.push_back(std::move(p));
            }
        }
    }
    std::stable_partition(v.problems.begin(), v.problems.end(), [](const Problem& p) { return p.blocking; });
    return v;
}

Document::Document(DocumentId documentIdentity, DocumentKind kind, std::filesystem::path path,
                   std::string relativePath)
    : documentId(documentIdentity), documentKind(kind), file(std::move(path)),
      relative(std::move(relativePath)) {}

std::string Document::title() const {
    return file.filename().string() + (fromDraft ? " (recovered)" : "");
}

const JsonText* Document::json() const {
    if (!parsedCurrent) {
        JsonError error;
        parsedText = JsonText::parse(working, &error);
        parseFailure = parsedText ? std::nullopt : std::optional<JsonError>(error);
        parsedCurrent = true;
    }
    return parsedText ? &*parsedText : nullptr;
}

const std::optional<JsonError>& Document::jsonError() const {
    json();
    return parseFailure;
}

const std::vector<Problem>& Document::problems() const {
    static const std::vector<Problem> none;
    return lastValidation ? lastValidation->problems : none;
}

DocumentFlags Document::flags() const {
    DocumentFlags f;
    f.loading = loadingNow;
    f.modified = modified();
    f.validating = validatingNow;
    if (documentKind == DocumentKind::Effect && !loadingNow) {
        f.previewOutdated = !activeRevision || activeRevision->hash != workingHash || !refreshList.empty() ||
                            activeRevision->resourceStamp != resources || preparedRevision.has_value();
    }
    f.conflict = currentConflict.has_value();
    f.readOnly = readOnly();
    f.saving = !savesInFlight.empty();
    f.missingOnDisk = deletedOnDisk;
    return f;
}

EditOutcome Document::refuseWhenReadOnly() const {
    EditOutcome outcome;
    if (loadingNow) {
        outcome.error = "the document is still being read";
        return outcome;
    }
    if (!readOnlyList.empty()) {
        outcome.error = "read only: " + readOnlyList.front().text;
        return outcome;
    }
    outcome.ok = true;
    return outcome;
}

bool Document::historyLocked() const {
    return loadingNow || std::any_of(readOnlyList.begin(), readOnlyList.end(), [](const ReadOnlyReason& r) {
               return r.cause != ReadOnlyReason::Cause::DuplicateId;
           });
}

void Document::textChanged() {
    workingHash = contentHash(working);
    parsedCurrent = false;
    documentStableId.clear();
    documentSchema.clear();
    if (const JsonText* doc = json(); doc && doc->value().is_object()) {
        const Json& root = doc->value();
        if (root.contains("id") && root["id"].is_string()) {
            documentStableId = root["id"].get<std::string>();
        }
        if (root.contains("schema") && root["schema"].is_string()) {
            documentSchema = root["schema"].get<std::string>();
        }
    }
}

void Document::replaceText(std::string description, std::string target, std::string newText, bool record) {
    if (edits.live()) {
        edits.commitLive(working);
    }
    if (record) {
        edits.record(std::move(description), std::move(target), working, newText);
    }
    working = std::move(newText);
    textChanged();
}

EditOutcome Document::edit(std::string description, std::string target, std::string newText) {
    EditOutcome outcome = refuseWhenReadOnly();
    if (!outcome) {
        return outcome;
    }
    if (edits.live()) {
        edits.commitLive(working);
    }
    if (newText != working) {
        edits.record(std::move(description), std::move(target), working, newText);
        working = std::move(newText);
        textChanged();
    }
    return outcome;
}

EditOutcome Document::setValue(std::string_view pointer, const Json& value, std::string description) {
    EditOutcome outcome = refuseWhenReadOnly();
    if (!outcome) {
        return outcome;
    }
    const JsonText* doc = json();
    if (!doc) {
        return {false, "the text is not JSON (" + jsonError()->text() + "): edit it as text first"};
    }
    if (const Json* now = doc->find(pointer); now && *now == value && now->type() == value.type()) {
        return outcome; // the same value: no entry
    }
    const JsonEdit change = doc->set(pointer, value);
    if (!change) {
        return {false, change.error};
    }
    std::string target = stablePathOf(doc->value(), pointer);
    return edit(description.empty() ? "Set " + target : std::move(description), std::move(target),
                change.text);
}

EditOutcome Document::removeValue(std::string_view pointer, std::string description) {
    EditOutcome outcome = refuseWhenReadOnly();
    if (!outcome) {
        return outcome;
    }
    const JsonText* doc = json();
    if (!doc) {
        return {false, "the text is not JSON (" + jsonError()->text() + "): edit it as text first"};
    }
    const JsonEdit change = doc->remove(pointer);
    if (!change) {
        return {false, change.error};
    }
    std::string target = stablePathOf(doc->value(), pointer);
    return edit(description.empty() ? "Remove " + target : std::move(description), std::move(target),
                change.text);
}

EditOutcome Document::beginLive(std::string description, std::string target) {
    EditOutcome outcome = refuseWhenReadOnly();
    if (outcome) {
        edits.beginLive(std::move(description), std::move(target), working);
    }
    return outcome;
}

EditOutcome Document::setLive(std::string newText) {
    if (!edits.live()) {
        return {false, "no live edit is open (call beginLive first)"};
    }
    if (newText != working) {
        working = std::move(newText);
        textChanged();
    }
    return {true, {}};
}

EditOutcome Document::setLiveValue(std::string_view pointer, const Json& value) {
    if (!edits.live()) {
        return {false, "no live edit is open (call beginLive first)"};
    }
    const JsonText* doc = json();
    if (!doc) {
        return {false, "the text is not JSON (" + jsonError()->text() + ")"};
    }
    const JsonEdit change = doc->set(pointer, value);
    if (!change) {
        return {false, change.error};
    }
    return setLive(change.text);
}

bool Document::commitLive() {
    return edits.commitLive(working);
}

bool Document::cancelLive() {
    std::optional<std::string> before = edits.cancelLive();
    if (!before) {
        return false;
    }
    if (*before != working) {
        working = std::move(*before);
        textChanged();
    }
    return true;
}

bool Document::undo() {
    if (edits.live()) {
        return cancelLive();
    }
    if (historyLocked()) {
        return false;
    }
    std::optional<std::string> text = edits.undo();
    if (!text) {
        return false;
    }
    working = std::move(*text);
    textChanged();
    return true;
}

bool Document::redo() {
    if (edits.live() || historyLocked()) {
        return false;
    }
    std::optional<std::string> text = edits.redo();
    if (!text) {
        return false;
    }
    working = std::move(*text);
    textChanged();
    return true;
}
} // namespace michelsonMorley
