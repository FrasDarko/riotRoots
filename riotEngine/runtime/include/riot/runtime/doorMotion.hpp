/// @file
/// @brief Sliding doors that open as someone comes near and close again behind them.
/// @details A level scene carries every door leaf as its own instance (Instance::door). Opening a
/// door only changes the leaves' Instance::offset: nothing is generated again, and the renderer
/// clips each leaf to its doorway. Feed in the points that should open doors: the player and other
/// actors, or the pointer in an editor.
///
/// @code
///   riot::paint::DoorMotion doors;
///   riot::paint::prepareLevelScene(scene, document, islands);
///   doors.update(scene, {}, 0);                          // a new scene takes over the door states
///   // every simulation step:
///   const riot::WorldPoint actors[] = {player.position};
///   if (doors.update(scene, actors, stepSeconds)) {      // a leaf moved: draw again
///   }
/// @endcode
#pragma once
#include "riot/render/painterlyRenderer.hpp"
#include <map>
#include <span>
#include <string>
#include <tuple>

namespace riot::paint {
/// @brief Opens each sliding door while an actor is near its doorway, with a mechanical ease.
class DoorMotion {
public:
    static constexpr double reachM = 2.4;       ///< Sideways reach from a doorway's middle that opens it.
    static constexpr double openSeconds = .45;  ///< From closed to fully open.
    static constexpr double closeSeconds = .65; ///< From fully open to closed.

    /// @brief Move every door of the scene `seconds` on and set its leaves' offsets.
    /// @details A door's state is kept by its room, wall and peer, so it survives a scene that is
    /// prepared again after an edit. Zero seconds only writes the current offsets.
    /// @param actors Points that open a door when they are within reachM of it and at its height.
    /// @return Whether any leaf moved.
    bool update(std::span<Instance> scene, std::span<const WorldPoint> actors, double seconds);

private:
    std::map<std::tuple<organic::Id, std::string, organic::Id>, double> phases;
};
} // namespace riot::paint
