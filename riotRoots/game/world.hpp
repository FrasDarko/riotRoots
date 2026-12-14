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
///   painter.draw(world.scene(), camera, viewport, {});     // every frame
///   riot::Bounds extent = world.bounds();                  // to frame the camera
/// @endcode
#pragma once
#include "riot/runtime/levelScene.hpp"

#include <filesystem>
#include <memory>
#include <vector>

namespace riotRoots {
/// @brief Owns one level's document, generated structures and render scene.
class World {
public:
    /// @brief Load a Foundry level and generate its content.
    /// @throws std::runtime_error (or a subclass) when the file is missing, malformed or unsupported.
    explicit World(const std::filesystem::path& levelFile);

    /// @return Everything to draw, in painter's order. Stable for the lifetime of the world.
    const std::vector<riot::paint::Instance>& scene() const {
        return instances;
    }
    /// @return The generated terrain of the level, or null when it has none. Draw it; for collision
    /// use ground(), which has the rooms dug in.
    const std::shared_ptr<const riot::LevelTerrain>& terrain() const {
        return generatedTerrain;
    }
    /// @return The rock as characters meet it: the terrain's ground with every room dug into it.
    const riot::GroundSurvey& ground() const {
        return islands.ground();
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
    riot::ConstructionIslands islands;
    std::vector<riot::paint::Instance> instances;
    riot::Bounds extent{};
    double loadMilliseconds{};
};
} // namespace riotRoots
