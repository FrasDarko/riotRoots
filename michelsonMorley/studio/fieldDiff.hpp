/// @file
/// @brief Differences between versions of a document field by field, matched by stable identity: what the
/// Compare view and the conflict dialog of an external change show (04.2).
/// @details Values are compared at their stable paths (jsonText.hpp): elements of arrays of objects are
/// matched by `id` (emitters, textures, lights, instances), else by `name` (parameters), else by index
/// (events, bursts, medium events). Arrays of numbers or of arrays (points, colours, ranges, curves) are
/// one value each. An element that exists in only some versions is one change at the element's path
/// (added or removed), not a change of every field inside it.
///
/// A three-way diff compares a local and an external version with their common base: each side's change is
/// added, removed or changed relative to the base, and a field is in conflict when both sides changed it
/// differently. A two-way diff is the three-way diff of (before, before, after): only the "external" side
/// changes. Merging fields is not offered (the work order leaves it for later, with a validation of the
/// whole result); the user keeps one version or the other.
///
/// @code
///   using namespace michelsonMorley;
///   FieldDiff diff = threeWayDiff(base.value(), local.value(), external.value());
///   for (const FieldChange& c : diff.changes) {
///       show(c.path, describe(c));            // "emitters[fire]/particle/lifetime: local 0.6 -> 0.8, ..."
///       if (c.conflict) { highlight(); }
///   }
/// @endcode
#pragma once
#include "studio/jsonText.hpp"

#include <optional>
#include <string>
#include <vector>

namespace michelsonMorley {
enum class ChangeKind { None, Added, Removed, Changed };
/// @return "unchanged", "added", "removed" or "changed".
const char* changeKindName(ChangeKind kind);

/// @brief One field (or element) that differs between the versions.
struct FieldChange {
    std::string path; ///< Stable path, e.g. "emitters[fire]/particle/lifetime"; empty for the whole document.
    std::optional<std::string> basePointer, localPointer, externalPointer; ///< Where it is in each version.
    std::optional<Json> base, local, external;                             ///< Its values (absent: missing).
    ChangeKind localChange = ChangeKind::None, externalChange = ChangeKind::None;
    bool conflict = false; ///< Both sides changed it, to different results.
};

struct FieldDiff {
    std::vector<FieldChange> changes; ///< In document order (base order, then what each side added).
    std::size_t conflicts() const;
    bool empty() const {
        return changes.empty();
    }
};

/// @brief Compare a local and an external version with their common base.
FieldDiff threeWayDiff(const Json& base, const Json& local, const Json& external);
/// @brief The changes from `before` to `after` (reported on the external side).
FieldDiff twoWayDiff(const Json& before, const Json& after);
/// @return One line for people: "local 0.6 -> 0.8; external 0.6 -> 1 (conflict)".
std::string describe(const FieldChange& change);
} // namespace michelsonMorley
