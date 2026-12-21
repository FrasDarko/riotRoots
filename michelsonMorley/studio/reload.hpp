/// @file
/// @brief What happens to an open document when its file changes on disk (04.1), and the conflict it can
/// lead to (04.2): the decision as a pure function, the four conflict actions and the conflict itself.
/// @details The flow of the work order, as the document store runs it:
///
/// ```
///   file event (watcher: settled, read whole, hashed)
///     same revision as the base, or one of our own saves in flight  -> nothing (the save confirms it)
///     the same text as the working copy                               -> it becomes the base, quietly
///     no local edits                 -> adopt it: base and working text (one history entry); the
///                                       candidate is validated with a new generation; the active
///                                       revision stays until a valid, current result arrives; stale
///                                       results are dropped; valid ones apply at the next tick()
///     local edits                    -> keep the working copy, store a recovery draft, Conflict with
///                                       the three-way field diff; the user chooses an action
///     the file was deleted           -> keep the working copy, mark it missing on disk (a conflict
///                                       whose external side does not exist)
/// ```
///
/// Actions: Keep Local (the draft stays; saving over the external revision then needs
/// `SaveOptions::overwriteExternal`), Load External (the draft is first stored as a recovery draft; one
/// history entry, so Undo brings the local text back), Save Local Copy (the working text to the drafts'
/// copies folder, outside the content), Compare (the diff, `Conflict::diff`).
///
/// A picture or map that changes is not a document change: the effects that use it keep their working
/// text, list it in `Document::awaitingRefresh()` and are validated again (the picture's size may have
/// changed); the preview re-reads it and calls `DocumentStore::resourcesRefreshed`. While an A/B
/// comparison or a measurement locks the preview (`DocumentStore::setApplyLocked`), new valid revisions
/// are prepared and applied when the lock ends.
///
/// @code
///   using namespace michelsonMorley;
///   const Revision external = revisionOf(event);           // a FileEvent from the watcher
///   std::set<ContentHash> ownSaves;                        // hashes of our saves still being written
///   ReloadDecision d = decideReload(doc.base(), doc.text(), ownSaves, external);
///   if (d == ReloadDecision::Conflict) { Conflict c = makeConflict(doc.base(), doc.text(), external); }
///   store.resolve(id, ConflictAction::LoadExternal);       // what the conflict dialog's buttons call
/// @endcode
#pragma once
#include "studio/document.hpp"
#include "studio/fileWatch.hpp"

#include <set>

namespace michelsonMorley {
enum class ReloadDecision {
    Nothing,     ///< The base revision again, or a save of ours in flight: nothing to do.
    SameAsLocal, ///< The disk now holds exactly the working text: it becomes the base.
    Adopt,       ///< No local edits: the external text becomes base and working copy.
    Conflict,    ///< Local edits and another external text: keep both, ask the user.
    Deleted,     ///< The file is gone: keep the working copy, mark it missing.
};
/// @return The name for logs and tests.
const char* reloadDecisionName(ReloadDecision decision);

/// @brief Decide what an external revision means for a document.
/// @param base The base revision (`exists == false` for a document never saved).
/// @param working The working text.
/// @param ownSaves Hashes our own saves of this document are writing right now.
/// @param external What the disk holds now.
ReloadDecision decideReload(const Revision& base, const std::string& working,
                            const std::set<ContentHash>& ownSaves, const Revision& external);

enum class ConflictAction { KeepLocal, LoadExternal, SaveLocalCopy, Compare };
/// @return "Keep Local", "Load External", "Save Local Copy", "Compare".
const char* conflictActionName(ConflictAction action);

/// @brief The conflict between a working text and an external revision, with the field diff when all three
/// texts are JSON.
Conflict makeConflict(const Revision& base, const std::string& working, const Revision& external);

/// @return The revision a file event describes. @pre the event kept its content when the file exists.
Revision revisionOf(const FileEvent& event);
} // namespace michelsonMorley
