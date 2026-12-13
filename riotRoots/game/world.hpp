/// @file
/// @brief The loaded level: what Foundry authored, and everything the engine generated from it.
/// @details A level file stores only authored intent (surfaces, rooms, mounts, seeds). Loading runs
/// the engine's generators once and keeps their results for the whole session; nothing is generated
/// while playing.
///
/// @code
///   riotRoots::World world(assets / "levels/examples/works.json");
///   painter.draw(world.scene(), camera, viewport, {});     // every frame
///   riot::Bounds extent = world.bounds();                  // to frame the camera
/// @endcode
#pragma once
#include "riot/runtime/levelScene.hpp"

#include <filesystem>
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
    riot::ConstructionIslands islands;
    std::vector<riot::paint::Instance> instances;
    riot::Bounds extent{};
    double loadMilliseconds{};
};
} // namespace riotRoots
