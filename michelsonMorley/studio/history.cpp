#include "studio/history.hpp"

#include <utility>

namespace michelsonMorley {
bool History::record(std::string description, std::string target, std::string textBefore,
                     std::string textAfter) {
    if (textBefore == textAfter) {
        return false;
    }
    entries.erase(entries.begin() + std::ptrdiff_t(position), entries.end());
    HistoryEntry entry{std::move(description), std::move(target), std::move(textBefore),
                       std::move(textAfter),   currentState,      nextState++};
    currentState = entry.stateAfter;
    entries.push_back(std::move(entry));
    while (entries.size() > limit) {
        entries.pop_front(); // the save point may now be unreachable: then the document stays modified
    }
    position = entries.size();
    return true;
}

std::optional<std::string> History::undo() {
    if (!canUndo()) {
        return std::nullopt;
    }
    const HistoryEntry& entry = entries[--position];
    currentState = entry.stateBefore;
    return entry.textBefore;
}

std::optional<std::string> History::redo() {
    if (!canRedo()) {
        return std::nullopt;
    }
    const HistoryEntry& entry = entries[position++];
    currentState = entry.stateAfter;
    return entry.textAfter;
}

void History::beginLive(std::string description, std::string target, const std::string& currentText) {
    if (liveEdit) {
        commitLive(currentText);
    }
    liveEdit = Live{std::move(description), std::move(target), currentText};
}

bool History::commitLive(const std::string& finalText) {
    if (!liveEdit) {
        return false;
    }
    Live open = std::move(*liveEdit);
    liveEdit.reset();
    return record(std::move(open.description), std::move(open.target), std::move(open.textBefore), finalText);
}

std::optional<std::string> History::cancelLive() {
    if (!liveEdit) {
        return std::nullopt;
    }
    std::string before = std::move(liveEdit->textBefore);
    liveEdit.reset();
    return before;
}

void History::clear() {
    entries.clear();
    position = 0;
    liveEdit.reset();
    currentState = nextState++;
    savePoint = currentState;
}
} // namespace michelsonMorley
