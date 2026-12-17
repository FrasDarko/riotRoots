#pragma once
/// @file
/// @brief Internal to excavation: the passages dug through rock so that rooms in it can be reached.
#include "prkos/level/groundSurvey.hpp"
#include "prkos/level/levelDocument.hpp"
#include "prkos/procgen/architecture/architecture.hpp"
#include <vector>

namespace prkos::tunnels {
/// @brief A physical room with the box it needs in the ground.
struct Installed {
    const architecture::Region* region;
    Bounds box;
};
/// @brief A passage dug through rock: a generated room of purpose "passage" and the ground it removes.
struct Tunnel {
    architecture::Region region;
    std::vector<Bounds> boxes;
};
/// @brief Plan the tunnels for a set of rooms in the ground they were drawn in.
/// @details Two rooms whose facing sides lie in the same rock, at most 24 m apart and at floor heights a
/// ramp can join, are connected. A group of rooms (joined by shared walls or tunnels) with no side
/// open to the air then gets one tunnel out: level, or rising at 1:2 towards the surface, whichever is
/// shorter. A side the designer gave an opening other than automatic or passage is never tunnelled.
/// Each tunnel takes its geometry, frame and infill from the designer's settings for its identifier;
/// one whose settings make it collide with another room is dug as a plain tunnel instead.
/// @param rooms Physical rooms, sorted by identifier.
/// @param ground The ground as generated, before any digging.
/// @param edits The designer's tunnel settings (LevelDocument::tunnels).
std::vector<Tunnel> plan(const std::vector<Installed>& rooms, const GroundSurvey& ground,
                         const std::map<Id, TunnelEdit>& edits);
} // namespace prkos::tunnels
