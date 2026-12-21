/// @file
/// @brief One open document (an effect, a preview scene or a quality profile) in its four states, its
/// history and its flags, and the validation of a text.
/// @details The four states of the work order (02.2):
///
/// | State | Here | Meaning |
/// | --- | --- | --- |
/// | base revision | `base()` | the text and `contentHash` last accepted from disk: what conflicts are
/// checked against | | working copy | `text()` | what the user sees and edits; may be unfinished, with
/// visible problems | | candidate | `candidate()` | the revision sent to validation (generation, hash) | |
/// active valid revision | `active()` | effects only: the last valid definition, which the preview plays |
///
/// The working copy changes only through the edit functions below (each one history entry, or one live
/// edit) and through the store's reload and conflict actions (which are history entries too, so Undo
/// brings back what was there). The store validates every new working text on its job thread; until a
/// newer valid result arrives the preview keeps the active revision (`Preview outdated`). A failed first
/// validation leaves no active revision and the problems visible.
///
/// Flags (`flags()`): Modified (working text differs from the base), Validating (a candidate is out),
/// Preview outdated (the active revision is not the working text, or pictures changed and the preview
/// has not re-read them), Conflict (the disk has a revision the user has not accepted), Read only (with
/// reasons: a schema this build cannot read, an id another file also uses).
///
/// Validation (`validateText`) is the runtime's own: `prkos::aether::parseEffect` with the app's image
/// probe, plus checks that need more than one file (an event's `effect` must be known to the catalog).
/// Problems carry the JSON pointer, its stable path and its line and column in the text.
///
/// UI thread only (the store's jobs copy what they need).
///
/// @code
///   using namespace michelsonMorley;
///   Document& doc = *store.find(id);
///   doc.setValue("/emitters/0/particle/lifetime", 0.8);          // one entry "Set particle/lifetime"
///   doc.beginLive("Drag rate", "emitters[spray]/rate");          // a slider is pressed
///   doc.setLiveValue("/emitters/0/rate", 140);                   // each frame while dragging: no entry
///   doc.commitLive();                                            // released: one entry
///   if (doc.flags().previewOutdated) { label("Preview shows an earlier revision"); }
///   for (const Problem& p : doc.problems()) { list(p.position.line, p.message); }
///   doc.undo();
/// @endcode
#pragma once
#include "studio/fieldDiff.hpp"
#include "studio/files.hpp"
#include "studio/hashing.hpp"
#include "studio/history.hpp"
#include "studio/jobs.hpp"
#include "studio/jsonText.hpp"

#include "prkos/aether/library.hpp"

#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace michelsonMorley {
/// @brief A text with its identity, as read from or written to disk.
struct Revision {
    std::string text;
    ContentHash hash = 0;
    bool exists = true; ///< false: no file (a new document, or one deleted on disk).
};

/// @brief One thing wrong with a document, located in its text.
struct Problem {
    std::string pointer;    ///< JSON pointer of the field ("" for the document as a whole).
    std::string stablePath; ///< The same by identity: "emitters[debris]/particle/lifetime".
    std::string received;   ///< What was there.
    std::string expected;   ///< What would be right.
    std::string message;    ///< One line for people (Aether's `Problem::text()` for effects).
    TextPosition position;  ///< Line and column of the field (or of its nearest existing parent).
    bool blocking = true;   ///< An error (refuses saving an effect, refused by Aether); else a warning.
};

/// @brief The result of validating one text.
struct Validation {
    ContentHash hash = 0; ///< Of the text that was validated.
    std::uint64_t generation = 0;
    std::uint64_t resourceStamp = 0;    ///< The document's resource stamp at submission (pictures re-read).
    std::vector<Problem> problems;      ///< Errors first, then warnings.
    std::vector<std::string> unchecked; ///< Checks Aether could not run (no image probe).
    std::vector<std::string> files;     ///< Pictures and maps it uses, relative to the content root.
    std::vector<std::string> effects;   ///< Other effects its events start, by id.
    std::shared_ptr<const prkos::aether::EffectDefinition> definition; ///< Effects without errors.
    std::size_t errors() const;
    std::size_t warnings() const;
    bool ok() const {
        return errors() == 0;
    }
};

/// @brief Checks of scenes and profiles, supplied by their owners (studio/previewScene.hpp, ...): called on
/// the job thread with the parsed text; must be thread-safe (a pure function).
using ExtraValidator = std::function<std::vector<Problem>(const JsonText& document)>;

/// @brief What validation may consult besides the text. Copied into jobs; everything must be thread-safe.
struct ValidationInputs {
    std::string sourceName;           ///< Relative path, for Aether's messages.
    prkos::aether::ImageProbe images; ///< The app's picture probe (thread-safe), or empty.
    std::shared_ptr<const std::set<std::string>> knownEffects; ///< Ids an event may start; null: unchecked.
    ExtraValidator extra; ///< Scenes and profiles: their own checks; may be empty.
};

/// @brief Validate a text of a kind: JSON, schema version, then Aether's loader (effects) or `extra`.
Validation validateText(DocumentKind kind, std::string_view text, const ValidationInputs& inputs);
/// @return Why a document with this schema value cannot be edited by this build, or empty when it can.
/// A missing schema is not a reason (validation reports it).
std::string schemaRefusal(DocumentKind kind, const Json& document);
/// @return The pictures and maps an effect's textures name (relative to the content root), in order.
std::vector<std::string> effectFiles(const Json& effect);
/// @return The ids of other effects an effect's events start, or the effects a scene's instances play.
std::vector<std::string> referencedEffects(DocumentKind kind, const Json& document);

/// @brief The active valid revision of an effect: what the preview plays.
struct ActiveRevision {
    std::shared_ptr<const prkos::aether::EffectDefinition> definition;
    std::string text;
    ContentHash hash = 0;
    std::uint64_t serial = 0;        ///< Grows with each new active revision of this document.
    std::uint64_t resourceStamp = 0; ///< Pictures as of this stamp (see Document::resourceStamp()).
};

/// @brief An external revision the user has not accepted, with the three-way diff against the local text.
struct Conflict {
    Revision external;           ///< What is on disk now (exists false: the file was deleted).
    FieldDiff diff;              ///< base -> local and base -> external, field by field.
    bool diffAvailable = false;  ///< false when one of the texts is not JSON (compare the texts then).
    bool keptLocal = false;      ///< The user chose Keep Local: saving over `external` needs confirmation.
    std::filesystem::path draft; ///< The recovery draft stored when the conflict began, if any.
};

/// @brief Why a document is read only.
struct ReadOnlyReason {
    enum class Cause { Schema, DuplicateId, Loading } cause = Cause::Schema;
    std::string text; ///< For people, complete: "schema prkos.aether.effect/2 is newer than ...".
    std::vector<std::string> otherPaths; ///< DuplicateId: the other documents that use the id.
};

/// @brief What a save produced, for the status bar and the Save All list.
struct SaveReport {
    enum class Status { Started, Saved, Refused, Conflict, Failed } status = Status::Started;
    std::uint64_t document = 0;
    std::string relativePath;
    std::string message; ///< For people; says which document and what happened.
};

struct DocumentFlags {
    bool loading = false;
    bool modified = false;
    bool validating = false;
    bool previewOutdated = false;
    bool conflict = false;
    bool readOnly = false;
    bool saving = false;
    bool missingOnDisk = false; ///< The file was deleted on disk (the working copy is kept).
};

/// @brief The result of an edit command.
struct EditOutcome {
    bool ok = false;
    std::string error; ///< Why it was refused ("read only: ...", a JSON edit error).
    explicit operator bool() const {
        return ok;
    }
};

using DocumentId = std::uint64_t;

class Document {
public:
    DocumentId id() const {
        return documentId;
    }
    DocumentKind kind() const {
        return documentKind;
    }
    /// @return The absolute path (in memory only). New documents have their proposed path.
    const std::filesystem::path& path() const {
        return file;
    }
    /// @return The path relative to the content root: what reports and the session show.
    const std::string& relativePath() const {
        return relative;
    }
    /// @return The name for a tab: the file name, "(recovered)" for a draft opened as a working copy.
    std::string title() const;
    /// @return The `id` written in the working text (empty when it has none).
    const std::string& stableId() const {
        return documentStableId;
    }
    /// @return The `schema` written in the working text.
    const std::string& schema() const {
        return documentSchema;
    }
    /// @return Whether this is a recovery draft opened as its own working copy.
    bool recovered() const {
        return fromDraft;
    }

    const Revision& base() const {
        return baseRevision;
    }
    const std::string& text() const {
        return working;
    }
    ContentHash textHash() const {
        return workingHash;
    }
    /// @return The working text parsed with spans, or null when it is not JSON (see jsonError()).
    const JsonText* json() const;
    /// @return Why the working text is not JSON, when it is not.
    const std::optional<JsonError>& jsonError() const;
    const History& history() const {
        return edits;
    }

    /// @return The candidate out for validation: generation and hash (none before the first).
    struct Candidate {
        std::uint64_t generation = 0;
        ContentHash hash = 0;
        std::uint64_t resourceStamp = 0;
    };
    const std::optional<Candidate>& candidate() const {
        return currentCandidate;
    }
    /// @return The latest validation result that is not stale (may be of an older text while Validating).
    const std::optional<Validation>& validation() const {
        return lastValidation;
    }
    /// @return Problems of the latest validation (empty before the first).
    const std::vector<Problem>& problems() const;
    /// @return The active valid revision (effects), or none: no valid revision yet.
    const std::optional<ActiveRevision>& active() const {
        return activeRevision;
    }
    /// @return A valid revision prepared while applying was locked (A/B, measurement), applied on unlock.
    const std::optional<ActiveRevision>& prepared() const {
        return preparedRevision;
    }
    /// @return The latest refused revision (hash and problems), cleared when a valid one follows it.
    const std::optional<Validation>& refused() const {
        return refusedRevision;
    }
    /// @return Pictures that changed on disk since the preview last read them (relative paths).
    const std::vector<std::string>& awaitingRefresh() const {
        return refreshList;
    }
    /// @return Grows each time a picture of the document changes on disk (the preview re-stages then).
    std::uint64_t resourceStamp() const {
        return resources;
    }

    DocumentFlags flags() const;
    bool modified() const {
        return !loadingNow && (working != baseRevision.text || !baseRevision.exists);
    }
    bool readOnly() const {
        return !readOnlyList.empty();
    }
    const std::vector<ReadOnlyReason>& readOnlyReasons() const {
        return readOnlyList;
    }
    const std::optional<Conflict>& conflict() const {
        return currentConflict;
    }
    const std::optional<SaveReport>& lastSave() const {
        return lastSaveReport;
    }
    /// @return Why the file could not be read when it was opened; empty otherwise.
    const std::string& loadError() const {
        return loadFailure;
    }

    /// @brief Replace the working text as one command (any edit of the text panel, structural commands).
    EditOutcome edit(std::string description, std::string target, std::string newText);
    /// @brief Set one value (adds the member when missing). Description and target default to the field.
    EditOutcome setValue(std::string_view pointer, const Json& value, std::string description = {});
    /// @brief Remove one member or element.
    EditOutcome removeValue(std::string_view pointer, std::string description = {});

    /// @brief Start a live edit (slider pressed, typing begun). Refused when read only.
    EditOutcome beginLive(std::string description, std::string target);
    /// @brief During a live edit: show a new text at once, without a history entry.
    EditOutcome setLive(std::string newText);
    /// @brief During a live edit: set one value at once, without a history entry.
    EditOutcome setLiveValue(std::string_view pointer, const Json& value);
    /// @brief End the live edit: one entry from the text at its start (none when unchanged).
    bool commitLive();
    /// @brief Esc: back to the text at the start of the live edit.
    bool cancelLive();
    bool live() const {
        return edits.live();
    }

    /// @brief Undo the last command (cancels an open live edit first). @return Whether the text changed.
    /// Allowed while read only for a duplicate id (the id may have come from the edit being undone).
    bool undo();
    bool redo();

private:
    friend class DocumentStore;
    Document(DocumentId id, DocumentKind kind, std::filesystem::path file, std::string relative);

    /// @brief Replace the working text without the read-only check: the store's reload and conflict
    /// actions, which are history entries too.
    void replaceText(std::string description, std::string target, std::string newText, bool record);
    void textChanged();
    EditOutcome refuseWhenReadOnly() const;
    /// @return Whether Undo and Redo are refused: while loading or for a schema this build cannot read (a
    /// duplicate id does not stop them, so an edit that caused it can be undone).
    bool historyLocked() const;

    DocumentId documentId;
    DocumentKind documentKind;
    std::filesystem::path file;
    std::string relative;
    std::string documentStableId;
    std::string documentSchema;
    bool fromDraft = false;
    bool loadingNow = false;
    bool onDisk = false;
    bool deletedOnDisk = false;

    Revision baseRevision;
    std::string working;
    ContentHash workingHash = 0;
    History edits;
    mutable std::optional<JsonText> parsedText;
    mutable std::optional<JsonError> parseFailure;
    mutable bool parsedCurrent = false;

    std::shared_ptr<Generation> validationGeneration = std::make_shared<Generation>();
    std::optional<Candidate> currentCandidate;
    bool validatingNow = false;
    std::optional<Validation> lastValidation;
    std::optional<ActiveRevision> activeRevision;
    std::optional<ActiveRevision> preparedRevision;
    std::optional<Validation> refusedRevision;
    std::uint64_t activeSerials = 0;
    std::uint64_t resources = 0;
    std::vector<std::string> refreshList;
    std::vector<ReadOnlyReason> readOnlyList;
    std::optional<Conflict> currentConflict;
    std::optional<SaveReport> lastSaveReport;
    std::set<ContentHash> savesInFlight; ///< Hashes being written by our own saves (recognised by content).
    std::string loadFailure;
    ContentHash lastDraftHash = 0;     ///< The working text last written as a periodic recovery draft.
    std::filesystem::path watchedFile; ///< What the store asked the watcher to watch.
    std::vector<std::filesystem::path> watchedPictures; ///< Pictures of the last validation, watched.
};
} // namespace michelsonMorley
