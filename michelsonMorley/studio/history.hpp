/// @file
/// @brief Undo and redo of one document by whole-text snapshots, live edits that make one entry, and the
/// save point.
/// @details An entry keeps the document's text before and after a command, so Undo and Redo restore the
/// exact bytes: references, order, keys and value sources come back with it, whatever the command did
/// (one number or the duplicate of an emitter with its events). The target is a stable path
/// (`emitters[fire]/particle/size`, see jsonText.hpp) for labels and for selecting what changed; it never
/// decides what Undo touches.
///
/// A live edit (the drag of a slider, typing into a field) shows each value at once but makes one entry:
/// `beginLive` keeps the text at the start, the document changes without entries meanwhile, `commitLive`
/// makes one entry from the start text to the last one, `cancelLive` (Esc) gives back the start text.
///
/// Every state of the document has a serial number; the save point is the serial of the state that was
/// written to disk, so returning to it (by Undo or Redo) is "not modified" again. At most `depthLimit`
/// entries are kept; the oldest go first. Selection, zoom and diagnostic views never make entries: they
/// do not call this. Each document has its own history. UI thread only.
///
/// @code
///   History history;
///   history.record("Change size", "emitters[fire]/particle/size", before, after);
///   if (auto text = history.undo()) { working = *text; }       // the text before the change
///   history.beginLive("Drag rate", "emitters[spray]/rate", working);
///   ... working = textWithRate(v); ...                          // no entries while dragging
///   history.commitLive(working);                                // one entry for the whole drag
///   history.setSavePoint();  bool clean = history.atSavePoint();
/// @endcode
#pragma once
#include <cstddef>
#include <cstdint>
#include <deque>
#include <optional>
#include <string>

namespace michelsonMorley {
/// @brief One command: what it was called, what it aimed at and the whole text around it.
struct HistoryEntry {
    std::string description; ///< For the Edit menu: "Undo <description>".
    std::string target;      ///< Stable path of what changed; empty for the whole document.
    std::string textBefore, textAfter;
    std::uint64_t stateBefore = 0, stateAfter = 0; ///< Serials of the states it connects.
};

class History {
public:
    explicit History(std::size_t depthLimit = 200) : limit(depthLimit == 0 ? 1 : depthLimit) {}

    /// @brief Add a finished command (clears what could be redone). Equal texts make no entry.
    /// @return Whether an entry was made.
    bool record(std::string description, std::string target, std::string textBefore, std::string textAfter);

    bool canUndo() const {
        return position > 0 && !liveEdit;
    }
    bool canRedo() const {
        return position < entries.size() && !liveEdit;
    }
    /// @return The entry Undo would revert, or null.
    const HistoryEntry* undoEntry() const {
        return canUndo() ? &entries[position - 1] : nullptr;
    }
    /// @return The entry Redo would apply, or null.
    const HistoryEntry* redoEntry() const {
        return canRedo() ? &entries[position] : nullptr;
    }
    /// @return The text to restore, or nothing when there is nothing to undo (or a live edit is open).
    std::optional<std::string> undo();
    /// @return The text to restore, or nothing when there is nothing to redo (or a live edit is open).
    std::optional<std::string> redo();

    /// @brief Start a live edit from the document's current text. A live edit already open is committed
    /// first with `currentText` as its end.
    void beginLive(std::string description, std::string target, const std::string& currentText);
    /// @return Whether a live edit is open.
    bool live() const {
        return liveEdit.has_value();
    }
    /// @brief End the live edit with one entry from its start text to `finalText` (none when equal).
    /// @return Whether an entry was made.
    bool commitLive(const std::string& finalText);
    /// @brief Abandon the live edit. @return The text at its start (the caller puts it back), or nothing
    /// when no live edit is open.
    std::optional<std::string> cancelLive();

    /// @brief The current state is what is on disk now.
    void setSavePoint() {
        savePoint = currentState;
    }
    /// @brief Mark a state other than the current one as saved (an asynchronous save finished after
    /// later edits: those stay modified).
    void setSavePoint(std::uint64_t state) {
        savePoint = state;
    }
    /// @brief No state is what is on disk (the file changed or vanished under us).
    void clearSavePoint() {
        savePoint = ~std::uint64_t(0);
    }
    bool atSavePoint() const {
        return !liveEdit && currentState == savePoint;
    }
    /// @return The serial of the current state. Serials are never reused, not even after `clear`, so a save
    /// that finishes late can never mark an unrelated state as saved.
    std::uint64_t state() const {
        return currentState;
    }
    std::size_t size() const {
        return entries.size();
    }
    /// @brief Forget everything (a document opened anew); the current text gets a new serial and is saved.
    void clear();

private:
    std::deque<HistoryEntry> entries;
    std::size_t position = 0; ///< Entries [0, position) are done; [position, size) can be redone.
    std::size_t limit;
    std::uint64_t currentState = 0;
    std::uint64_t nextState = 1;
    std::uint64_t savePoint = 0;
    struct Live {
        std::string description, target, textBefore;
    };
    std::optional<Live> liveEdit;
};
} // namespace michelsonMorley
