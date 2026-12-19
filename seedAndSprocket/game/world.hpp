/// @file
/// @brief The loaded level: what Foundry authored, and everything the engine generated from it.
/// @details A level file stores only authored intent (terrain curves, surfaces, rooms, buildings, mounts,
/// seeds). Loading runs the engine's generators once — the terrain first, because the structures and
/// buildings stand in its rock — and keeps their results for the whole session; nothing is generated
/// while playing. The buildings are cast as Foundry casts them (prkos::castBuildings): characters walk on
/// their floors and against their walls (ground()), and buildings() holds what is drawn of them.
///
/// @code
///   seedAndSprocket::World world(assets / "levels/examples/rock-gallery.json");
///   for (const prkos::Path& walk : world.ground().walks) { /* where to stand */ }
///   bool blocked = world.ground().solid({12, 4});           // collision, exact (metres)
///   prkos::paint::Backdrop backdrop{terrainLayer.quads(), earthLayer.quads(), world.daylight()};
///   world.buildings().show(backdrop);                       // every frame, look from perspective()
///   painter.draw(world.scene(), camera, viewport, look, false, backdrop);
///   prkos::Bounds extent = world.bounds();                  // to frame the camera
/// @endcode
#pragma once
#include "prkos/level/builtGround.hpp"
#include "prkos/level/earthworks.hpp"
#include "prkos/level/levelDaylight.hpp"
#include "prkos/runtime/buildingScene.hpp"
#include "prkos/runtime/levelScene.hpp"

#include <filesystem>
#include <memory>
#include <optional>
#include <vector>

namespace seedAndSprocket {
/// @brief Owns one level's document, generated structures and render scene.
class World {
public:
    /// @brief Load a Foundry level and generate its content.
    /// @throws std::runtime_error (or a subclass) when the file is missing, malformed or unsupported.
    explicit World(const std::filesystem::path& levelFile);

    /// @return The structures to draw, in painter's order. Stable for the lifetime of the world.
    const std::vector<prkos::paint::Instance>& scene() const {
        return instances;
    }
    /// @return The generated terrain of the level, or null when it has none. Draw it; for collision
    /// use ground(), which has the rooms dug in and the buildings set in.
    const std::shared_ptr<const prkos::LevelTerrain>& terrain() const {
        return generatedTerrain;
    }
    /// @return The rock laid over the rooms where they meet the terrain, or null without a terrain.
    /// Draw it after the rooms, placed like the terrain.
    const std::shared_ptr<const prkos::Earthworks>& earthworks() const {
        return generatedEarthworks;
    }
    /// @return The ground as characters meet it: the terrain's rock with every earlier room dug into it,
    /// less what the buildings set into it take, with the buildings' solid and floors and the drawn paths.
    const prkos::BuiltGround& ground() const {
        return *builtGround;
    }
    /// @return The buildings as they are drawn, with what they take of the rock and leave on it.
    const prkos::paint::BuildingScene& buildings() const {
        return buildingScene;
    }
    /// @return How much of the sky and the sun reaches each point of the level: rooms, tunnels and caves.
    /// Given to the renderer with the rock, so that rooms, rock and models are lit alike.
    const std::shared_ptr<const prkos::geometry::Daylight>& daylight() const {
        return daylightMap;
    }
    /// @return How the level is seen: the view angle and sun of the rock and the rooms.
    const prkos::Perspective& perspective() const {
        return document.perspective;
    }
    /// @return The rectangle the level plays in, in metres (+Y down): all that was drawn and all that was
    /// cast from it (arena::levelExtent).
    prkos::Bounds bounds() const {
        return extent;
    }
    /// @return How long loading and generation took, in milliseconds.
    double loadMs() const {
        return loadMilliseconds;
    }

private:
    prkos::LevelDocument document;
    std::shared_ptr<const prkos::LevelTerrain> generatedTerrain;
    std::shared_ptr<const prkos::Earthworks> generatedEarthworks;
    prkos::ConstructionIslands islands;
    std::optional<prkos::BuiltGround> builtGround;
    prkos::paint::BuildingScene buildingScene;
    prkos::LevelDaylight daylightCache;
    std::shared_ptr<const prkos::geometry::Daylight> daylightMap;
    std::vector<prkos::paint::Instance> instances;
    prkos::Bounds extent{};
    double loadMilliseconds{};
};
} // namespace seedAndSprocket
