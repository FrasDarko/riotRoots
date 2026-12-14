/// @file
/// @brief The loaded level: what Foundry authored, and everything the engine generated from it.
/// @details A level file stores only authored intent (terrain curves, surfaces, rooms, mounts,
/// seeds). Loading runs the engine's generators once — the terrain first, because the structures
/// stand on its ground — and keeps their results for the whole session; nothing is generated while
/// playing.
///
/// @code
///   riotRoots::World world(assets / "levels/examples/rock-gallery.json");
///   for (const riot::Path& walk : world.ground().walks) { /* where to stand, rooms dug in */ }
///   for (const auto& [id, solid] : world.ground().solids) { /* solid->contains(p): collision */ }
///   world.advance(stepSeconds, actors);                     // every step: doors open and close
///   painter.draw(world.scene(), camera, viewport, look);   // every frame, look from perspective()
///   earthLayer.draw(camera, viewport);                     // world.earthworks(): rock over the rooms
///   riot::Bounds extent = world.bounds();                  // to frame the camera
/// @endcode
#pragma once
#include "riot/level/earthworks.hpp"
#include "riot/runtime/doorMotion.hpp"
#include "riot/runtime/levelScene.hpp"

#include <filesystem>
#include <memory>
#include <span>
#include <vector>

namespace riotRoots {
/// @brief Owns one level's document, generated structures and render scene.
class World {
public:
    /// @brief Load a Foundry level and generate its content.
    /// @throws std::runtime_error (or a subclass) when the file is missing, malformed or unsupported.
    explicit World(const std::filesystem::path& levelFile);

    /// @return Everything to draw, in painter's order. Only door leaves move (see advance).
    const std::vector<riot::paint::Instance>& scene() const {
        return instances;
    }
    /// @brief Advance the world by `seconds`: doors open for the actors near them and close again.
    void advance(double seconds, std::span<const riot::WorldPoint> actors) {
        doors.update(instances, actors, seconds);
    }
    /// @return The generated terrain of the level, or null when it has none. Draw it; for collision
    /// use ground(), which has the rooms dug in.
    const std::shared_ptr<const riot::LevelTerrain>& terrain() const {
        return generatedTerrain;
    }
    /// @return The rock laid over the rooms where they meet the terrain, or null without a terrain.
    /// Draw it after the rooms, placed like the terrain.
    const std::shared_ptr<const riot::Earthworks>& earthworks() const {
        return generatedEarthworks;
    }
    /// @return The rock as characters meet it: the terrain's ground with every room dug into it.
    const riot::GroundSurvey& ground() const {
        return islands.ground();
    }
    /// @return How the level is seen: the view angle and sun of the rock and the rooms.
    const riot::Perspective& perspective() const {
        return document.perspective;
    }
    /// @return The rectangle that encloses all authored content, in metres (+Y down).
    riot::Bounds bounds() const {
        return extent;
    }
    /// @return How long loading and generation took, in milliseconds.
    double loadMs() const {
        return loadMilliseconds;
    }

private:
    riot::LevelDocument document;
    std::shared_ptr<const riot::LevelTerrain> generatedTerrain;
    std::shared_ptr<const riot::Earthworks> generatedEarthworks;
    riot::ConstructionIslands islands;
    std::vector<riot::paint::Instance> instances;
    riot::paint::DoorMotion doors;
    riot::Bounds extent{};
    double loadMilliseconds{};
};
} // namespace riotRoots
