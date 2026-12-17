/// @file
/// @brief Rooms dug into the ground: the ground of a level with its rooms cut out of it.
/// @details A room drawn into rock does not have to be placed on the surface. Every physical room
/// (a region with a room envelope on the gameplay plane) whose interior reaches into a solid is dug
/// in: its installation, the interior plus its walls, roof and floor slab, is removed from every
/// solid it overlaps, in strips that follow the top of its shell. Where that shape would break through
/// the rock over the room, or cut a walk line on it, the room is dug for less of its shape. Walk lines
/// through the box end at its sides. The room builds its own floor slab in the cut, and the rock left under
/// the slab carries it (architecture: "room-excavation"). A room standing on the ground, its slab in it or
/// up to 0.18 m over it, is set into it the same way, so it always lies on a floor of its own. A room that
/// only touches the ground with a wall is not dug in.
///
/// Rooms in the rock are also given ways in. Two rooms facing each other through rock are joined
/// by a tunnel (a ramp if their floors differ), and a group of rooms closed in by rock gets one tunnel
/// out, level or climbing to the surface. Tunnels are generated rooms of purpose "passage": they
/// are dug like rooms and built like rooms, with an open end. Every change of slope of a tunnel's
/// floor is rounded, and a tunnel out runs on past the rock until its floor meets the ground outside,
/// so it is walked from end to end without a step.
///
/// ConstructionIslands digs before it generates anything, so rooms, decks and columns all see the dug
/// ground, and islands.ground() publishes it (use it for collision). The terrain itself, and its
/// painting, are not changed: the room is drawn over the cut.
///
/// @code
///   prkos::Excavator excavator;
///   const prkos::Excavation& dug = excavator.dig(document, terrain->ground);
///   for (const auto& [room, cavity] : dug.cuts) { /* cavity.box was removed for this room */ }
///   for (const auto& tunnel : dug.passages) { /* add to the regions that are generated */ }
///   islands.update(document, terrain->ground);   // does the same internally
/// @endcode
#pragma once
#include "prkos/level/groundSurvey.hpp"
#include "prkos/level/levelDocument.hpp"
#include <map>
#include <optional>

namespace prkos {
/// @brief What a room needs in the ground: its interior plus its walls, roof and floor slab, at the
/// fullest its shape can take (prkos/procgen/architecture/roomShape.hpp).
struct Installation {
    Bounds box;                 ///< All of it.
    std::vector<Bounds> strips; ///< Narrow boxes side by side, each up to the shell's top over it.
};
/// @param scale The share of the shape's departure from a plain box (architecture::roomOutline).
/// @return Nothing for regions that are not physical rooms on the gameplay plane.
std::optional<Installation> installation(const architecture::Region& region, std::uint32_t seed,
                                         double scale = 1.);

/// @brief The ground after digging in the rooms of one document.
struct Excavation {
    GroundSurvey ground;                     ///< Solids without the rooms' boxes, walk lines outside them.
    std::map<Id, architecture::Cavity> cuts; ///< Every room and passage dug in, with what it removed.
    /// Passages dug through the rock (purpose "passage"): generate them with the authored rooms.
    std::vector<architecture::Region> passages;
    bool operator==(const Excavation&) const = default;
};

/// @brief Digs rooms into ground and remembers its results, so that a solid no room touches, or one
/// cut by the same boxes as last time, keeps its identity (and the structures on it are reused).
class Excavator {
public:
    /// @return The dug ground, valid until the next call. Pure apart from the reuse of identical
    /// results: the same document and ground always give equal output.
    const Excavation& dig(const LevelDocument& document, const GroundSurvey& ground);

private:
    struct Cut {
        std::shared_ptr<const SolidRegion> source;
        std::vector<Bounds> boxes;
        std::vector<std::pair<Id, std::shared_ptr<const SolidRegion>>> pieces;
    };
    std::map<Id, Cut> previous;
    Excavation latest;
};
} // namespace prkos
