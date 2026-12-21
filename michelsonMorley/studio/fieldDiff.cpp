#include "studio/fieldDiff.hpp"

#include <algorithm>
#include <set>

namespace michelsonMorley {
namespace {
/// One version's value at a path, with its pointer; `value == nullptr` when the version has none.
struct Side {
    const Json* value = nullptr;
    std::string pointer;
};

bool sameValue(const Side& a, const Side& b) {
    if (!a.value || !b.value) {
        return !a.value && !b.value;
    }
    return *a.value == *b.value;
}

ChangeKind changeOf(const Side& base, const Side& side) {
    if (!base.value && !side.value) {
        return ChangeKind::None;
    }
    if (!base.value) {
        return ChangeKind::Added;
    }
    if (!side.value) {
        return ChangeKind::Removed;
    }
    return *base.value == *side.value ? ChangeKind::None : ChangeKind::Changed;
}

/// @return Whether an array is compared element by element: it holds objects only (or nothing).
bool arrayOfObjects(const Json& array) {
    return std::all_of(array.begin(), array.end(), [](const Json& e) { return e.is_object(); });
}

/// @return Whether every element has an identity and none repeats.
bool identified(const Json& array) {
    std::set<std::string> seen;
    for (const Json& element : array) {
        const std::string id = elementIdentity(element);
        if (id.empty() || !seen.insert(id).second) {
            return false;
        }
    }
    return true;
}

std::string childPath(const std::string& path, const std::string& key) {
    return path.empty() ? key : path + "/" + key;
}

class Differ {
public:
    FieldDiff diff;

    void compare(const std::string& path, const Side& base, const Side& local, const Side& external) {
        const Side* sides[3] = {&base, &local, &external};
        const bool allPresent = base.value && local.value && external.value;
        if (allPresent &&
            std::all_of(sides, sides + 3, [](const Side* s) { return s->value->is_object(); })) {
            compareObjects(path, base, local, external);
            return;
        }
        if (allPresent && std::all_of(sides, sides + 3, [](const Side* s) {
                return s->value->is_array() && arrayOfObjects(*s->value);
            })) {
            compareArrays(path, base, local, external);
            return;
        }
        leaf(path, base, local, external);
    }

private:
    void leaf(const std::string& path, const Side& base, const Side& local, const Side& external) {
        FieldChange change;
        change.localChange = changeOf(base, local);
        change.externalChange = changeOf(base, external);
        if (change.localChange == ChangeKind::None && change.externalChange == ChangeKind::None) {
            return;
        }
        change.path = path;
        change.conflict = change.localChange != ChangeKind::None &&
                          change.externalChange != ChangeKind::None && !sameValue(local, external);
        const auto keep = [](const Side& s, std::optional<std::string>& pointer, std::optional<Json>& value) {
            if (s.value) {
                pointer = s.pointer;
                value = *s.value;
            }
        };
        keep(base, change.basePointer, change.base);
        keep(local, change.localPointer, change.local);
        keep(external, change.externalPointer, change.external);
        diff.changes.push_back(std::move(change));
    }

    static Side member(const Side& parent, const std::string& key) {
        const auto found = parent.value->find(key);
        if (found == parent.value->end()) {
            return {};
        }
        return {&*found, pointerAppend(parent.pointer, key)};
    }

    void compareObjects(const std::string& path, const Side& base, const Side& local, const Side& external) {
        std::vector<std::string> keys;
        std::set<std::string> seen;
        for (const Side* s : {&base, &local, &external}) {
            for (const auto& [key, value] : s->value->items()) {
                if (seen.insert(key).second) {
                    keys.push_back(key);
                }
            }
        }
        for (const std::string& key : keys) {
            compare(childPath(path, key), member(base, key), member(local, key), member(external, key));
        }
    }

    void compareArrays(const std::string& path, const Side& base, const Side& local, const Side& external) {
        const bool byIdentity =
            identified(*base.value) && identified(*local.value) && identified(*external.value);
        if (byIdentity) {
            std::vector<std::string> ids;
            std::set<std::string> seen;
            for (const Side* s : {&base, &local, &external}) {
                for (const Json& element : *s->value) {
                    const std::string id = elementIdentity(element);
                    if (seen.insert(id).second) {
                        ids.push_back(id);
                    }
                }
            }
            const auto element = [](const Side& s, const std::string& id) -> Side {
                for (std::size_t k = 0; k < s.value->size(); ++k) {
                    if (elementIdentity((*s.value)[k]) == id) {
                        return {&(*s.value)[k], pointerAppend(s.pointer, k)};
                    }
                }
                return {};
            };
            for (const std::string& id : ids) {
                compare(path + "[" + id + "]", element(base, id), element(local, id), element(external, id));
            }
            return;
        }
        const std::size_t n = std::max({base.value->size(), local.value->size(), external.value->size()});
        const auto element = [](const Side& s, std::size_t k) -> Side {
            if (k >= s.value->size()) {
                return {};
            }
            return {&(*s.value)[k], pointerAppend(s.pointer, k)};
        };
        for (std::size_t k = 0; k < n; ++k) {
            compare(path + "[" + std::to_string(k) + "]", element(base, k), element(local, k),
                    element(external, k));
        }
    }
};

std::string shown(const std::optional<Json>& value) {
    if (!value) {
        return "(none)";
    }
    std::string text = compactJson(*value);
    if (text.size() > 60) {
        text = text.substr(0, 57) + "...";
    }
    return text;
}
} // namespace

const char* changeKindName(ChangeKind kind) {
    switch (kind) {
    case ChangeKind::None:
        return "unchanged";
    case ChangeKind::Added:
        return "added";
    case ChangeKind::Removed:
        return "removed";
    case ChangeKind::Changed:
        return "changed";
    }
    return "unchanged";
}

std::size_t FieldDiff::conflicts() const {
    return std::size_t(
        std::count_if(changes.begin(), changes.end(), [](const FieldChange& c) { return c.conflict; }));
}

FieldDiff threeWayDiff(const Json& base, const Json& local, const Json& external) {
    Differ differ;
    differ.compare("", {&base, ""}, {&local, ""}, {&external, ""});
    return std::move(differ.diff);
}

FieldDiff twoWayDiff(const Json& before, const Json& after) {
    return threeWayDiff(before, before, after);
}

std::string describe(const FieldChange& change) {
    std::string text;
    const auto side = [&](const char* name, ChangeKind kind, const std::optional<Json>& value) {
        if (kind == ChangeKind::None) {
            return;
        }
        if (!text.empty()) {
            text += "; ";
        }
        text += name;
        text += " ";
        text += changeKindName(kind);
        if (kind == ChangeKind::Changed) {
            text += " " + shown(change.base) + " -> " + shown(value);
        } else if (kind == ChangeKind::Added) {
            text += " " + shown(value);
        }
    };
    side("local", change.localChange, change.local);
    side("external", change.externalChange, change.external);
    if (change.conflict) {
        text += " (conflict)";
    }
    return text;
}
} // namespace michelsonMorley
