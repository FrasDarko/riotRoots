#include "studio/reload.hpp"

namespace michelsonMorley {
const char* reloadDecisionName(ReloadDecision decision) {
    switch (decision) {
    case ReloadDecision::Nothing:
        return "nothing";
    case ReloadDecision::SameAsLocal:
        return "same as local";
    case ReloadDecision::Adopt:
        return "adopt";
    case ReloadDecision::Conflict:
        return "conflict";
    case ReloadDecision::Deleted:
        return "deleted";
    }
    return "nothing";
}

ReloadDecision decideReload(const Revision& base, const std::string& working,
                            const std::set<ContentHash>& ownSaves, const Revision& external) {
    if (!external.exists) {
        return base.exists ? ReloadDecision::Deleted : ReloadDecision::Nothing;
    }
    if (base.exists && external.hash == base.hash && external.text == base.text) {
        return ReloadDecision::Nothing;
    }
    if (ownSaves.contains(external.hash)) {
        return ReloadDecision::Nothing; // our own save: its completion makes it the base
    }
    if (external.text == working) {
        return ReloadDecision::SameAsLocal;
    }
    const bool localEdits = !base.exists || working != base.text;
    return localEdits ? ReloadDecision::Conflict : ReloadDecision::Adopt;
}

const char* conflictActionName(ConflictAction action) {
    switch (action) {
    case ConflictAction::KeepLocal:
        return "Keep Local";
    case ConflictAction::LoadExternal:
        return "Load External";
    case ConflictAction::SaveLocalCopy:
        return "Save Local Copy";
    case ConflictAction::Compare:
        return "Compare";
    }
    return "Compare";
}

Conflict makeConflict(const Revision& base, const std::string& working, const Revision& external) {
    Conflict conflict;
    conflict.external = external;
    const std::optional<JsonText> b = JsonText::parse(base.exists ? base.text : std::string("{}"));
    const std::optional<JsonText> l = JsonText::parse(working);
    const std::optional<JsonText> e = JsonText::parse(external.exists ? external.text : std::string("{}"));
    if (b && l && e) {
        conflict.diff = external.exists ? threeWayDiff(b->value(), l->value(), e->value())
                                        : threeWayDiff(b->value(), l->value(), Json::object());
        conflict.diffAvailable = true;
    }
    return conflict;
}

Revision revisionOf(const FileEvent& event) {
    Revision revision;
    revision.exists = event.exists;
    revision.hash = event.exists ? event.hash : 0;
    revision.text = event.contentKept ? event.content : std::string();
    return revision;
}
} // namespace michelsonMorley
