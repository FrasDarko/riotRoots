/// @file
/// @brief What the designer decided about a level: its terrain, its buildings and how it is seen. Everything
/// else is derived from it (prkos::generateTerrain, prkos::castBuildings).
/// @details Saved as JSON, version 3, in metres with +Y down. The text a level was read from is kept, so what
/// it holds that this version does not know is neither shown nor lost: it is written back as it was, and
/// retainedFields() names what stands outside the records of rooms, tunnels, platforms and lines.
///
/// @code
///   auto level = prkos::LevelDocument::load("quay.json");
///   level.buildingRooms.push_back({level.allocateId("room"), {0, 8, -4, 0}});
///   level.save("quay.json");
/// @endcode
#pragma once

#include "prkos/core/grassEdits.hpp"
#include "prkos/level/levelTerrain.hpp"
#include "prkos/procgen/buildings/buildings.hpp"
#include "prkos/procgen/buildings/material.hpp"
#include "prkos/procgen/interiors/survey.hpp"
#include "prkos/procgen/lightFixtures/lamp.hpp"
#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace prkos {
/// @brief The way a lamp shines that lights in one direction only: a cone with a soft edge.
struct LampCone {
    double openingDeg = 60;  ///< From edge to edge.
    double headingDeg = 90;  ///< In the picture: 0 to the right, 90 down, 180 to the left, 270 up.
    double intoDepthDeg = 0; ///< Turned from there towards the rear walls, to 90; negative: to the viewer.
    /// How deep it stands in its hood: a deep one keeps the edge of its beam sharp in the fog, but what is
    /// nearer than this casts no shadow there.
    double hoodM = 0;
    bool operator==(const LampCone&) const = default;
};
/// @brief A lamp of the level, in level metres: a point that shines all round, a strip, or a cone.
struct LevelLamp {
    Id id;
    WorldPoint position{}; ///< Where it hangs in the level, like the corners of a room.
    std::array<float, 3> colour{1, .78f, .52f};
    double strength = 1, reachM = 4, radiusM = .05;
    double stripLengthM{}; ///< Length of a horizontal light strip in metres. Zero: a point lamp.
    /// How far behind the plane characters move in it hangs, metres; negative: nearer to the viewer.
    double depthM{};
    std::optional<LampCone> cone{}; ///< Shines one way only; not for a strip.
    double fogShare = 1;            ///< How much of its light the fog shows, 0 to 1.
    bool operator==(const LevelLamp&) const = default;
};
/// Authored in level metres. A missing atmosphere keeps legacy levels clear.
struct LevelAtmosphere {
    double density{}, gradient{}, referenceY{};
    std::array<float, 3> colour{.51f, .58f, .655f};
    WorldPoint wind{.3, 0};
    std::vector<LevelLamp> lamps;
    bool operator==(const LevelAtmosphere&) const = default;
};
/// @brief How the insides of the level's buildings are furnished, by rules (prkos/procgen/interiors). What
/// the rules make of it is derived (prkos/level/levelInteriors.hpp).
struct LevelInteriors {
    /// The plan that lights them, `assets/lighting/<name>.json`; empty: only the level's own lamps.
    std::string lighting;
    std::vector<interiors::RoomUse> uses; ///< What rooms are for, where their shape does not tell it.
    bool operator==(const LevelInteriors&) const = default;
};
/// @brief A named point: what it is for is the game's to know, by its name ("crawler-start").
struct LevelPlace {
    Id id;
    WorldPoint at{};
    bool operator==(const LevelPlace&) const = default;
};
/// @brief Authored planting policy. The editor's preview switch is always local to its window.
/// A named Nursery assembly, garden or library lives next to the level or in the staged vegetation directory.
struct LevelVegetation {
    bool inGame = false, grass = true, flowers = true, moss = true;
    std::uint32_t seed = 0; ///< Variation combined with the terrain seed.
    double density = .85, moisture = .65, wind = .4;
    std::string library;             ///< Empty selects the bundled species.
    std::vector<Bounds> clearings;   ///< World-space rectangles in which no roots are allowed.
    std::vector<grass::Bed> patches; ///< Local stroke history, one style per surface.
    bool operator==(const LevelVegetation&) const = default;
};

/// @brief A level as authored. Value-owned: no selection, camera, derived shape or command history is needed
/// to make the level again.
struct LevelDocument {
    static constexpr int version = 3; ///< Of the file format.

    /// The rock of the level, generated from walk curves (see levelTerrain.hpp); empty = no terrain.
    /// A file older than this block that has walks of the retired rock generator gets a terrain made from
    /// them when it is read, so that it keeps rock where it had it.
    std::optional<TerrainBrief> terrain;
    /// How the level is seen: the view angle and the sun of the rock and the buildings alike. Saved as
    /// `view` when it differs from the default.
    Perspective perspective{};
    LevelAtmosphere atmosphere{};   ///< Fog, wind and placed lights. No derived masks.
    LevelInteriors interiors{};     ///< Saved as `interiorsV1` when it says something.
    LevelVegetation vegetation{};   ///< Omitted when unchanged. No derived plants or view state.
    std::vector<LevelPlace> places; ///< Where the game puts something, such as who starts where.
    /// Rooms of the buildings, each cast in one piece with what it touches (prkos/procgen/buildings), as
    /// drawn, with their windows; saved with `buildingStyle`, `buildingOpenings`, `buildingTunnels` and
    /// `buildingPlatforms` as `buildingsV1`.
    std::vector<buildings::Room> buildingRooms;
    /// Tunnels cast with the buildings, as drawn: their lines of points and settings.
    std::vector<buildings::Tunnel> buildingTunnels;
    /// Platforms cast with the buildings, as drawn: the top lines of their slabs and their settings. Their
    /// supports are derived.
    std::vector<buildings::Platform> buildingPlatforms;
    buildings::Style buildingStyle{}; ///< How the level's buildings are cast.
    /// What they are cast from, saved with them as `material` (the palette by its name) where it differs
    /// from the default. Changes only how they look.
    buildings::Material buildingMaterial{};
    /// What the designer decided about the buildings' openings: proposals moved, resized or closed,
    /// and openings added. At most one per place (buildings::Opening::samePlace).
    std::vector<buildings::Opening> buildingOpenings;
    /// Lamps cast into the rooms, as decided (prkos/level/levelFixtures.hpp makes them); saved as
    /// `lightFixturesV1`. One whose room is gone is kept and not cast.
    std::vector<lightFixtures::Lamp> fixtures;

    /// @return The bounds of the building rooms and the points of building tunnels and platforms, in metres;
    /// nullopt for a level without them. The terrain's ground reaches under them (see prkos::terrainExtent).
    std::optional<Bounds> contentBounds() const;
    /// @return Names of the file's fields that this version does not know and that say something. They are
    /// saved as they were.
    const std::vector<std::string>& retainedFields() const {
        return preservedFields;
    }

    /// @brief Allocate a stable identifier, unlike any in the level or in the file it was read from.
    Id allocateId(std::string_view prefix);
    /// @brief Check the metric values and the identifiers. Throws std::invalid_argument on invalid data.
    void validate() const;
    /// @brief Parse a level. Another version, invalid data or an object of a kind this version does not know
    /// inside one it does raises an explicit diagnostic.
    static LevelDocument parse(std::string_view json);
    /// @brief Write the level as text, with what the file it was read from holds beyond it.
    std::string serialize() const;
    /// @brief Read a UTF-8 JSON file and return an independently owned, validated document.
    static LevelDocument load(const std::filesystem::path& path);
    /// @brief Write and close a temporary sibling file, then atomically replace the destination.
    void save(const std::filesystem::path& path) const;

private:
    std::set<Id> retainedIds; ///< Every identifier in the file, of unknown objects too.
    std::vector<std::string> preservedFields;
    std::uint64_t nextId{1}; ///< Persisted allocation cursor. Never derive identity from array position.
    std::shared_ptr<const std::string> source; ///< Immutable source shared across authored history snapshots.
};
} // namespace prkos
