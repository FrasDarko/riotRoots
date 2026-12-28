/// @file
/// @brief The loaded level: what Foundry authored, and everything the engine generated from it.
/// @details A level file stores only authored intent (terrain curves, rooms, tunnels and platforms, seeds).
/// Loading runs the engine's generators once — the terrain first, because the buildings stand in its rock —
/// and keeps their results for the whole session; nothing is generated while playing. The buildings are cast
/// as Foundry casts them (prkos::castBuildings): characters walk on their floors and against their walls
/// (ground()), and buildings() holds what is drawn of them.
///
/// @code
///   seedAndSprocket::World world(assets / "levels/examples/rock-gallery.json", [](LoadStage stage) { ... });
///   for (const prkos::Path& walk : world.ground().walks) { /* where to stand */ }
///   bool blocked = world.ground().solid({12, 4});           // collision, exact (metres)
///   prkos::paint::Backdrop level{.rock = terrainLayer.quads(), .daylight = world.daylight()};
///   world.buildings().show(level);                          // every frame, look from perspective()
///   painter.draw(camera, viewport, look, false, level);
///   prkos::Bounds extent = world.bounds();                  // to frame the camera
/// @endcode
#pragma once
#include "view/loadProgress.hpp"

#include "prkos/level/builtGround.hpp"
#include "prkos/level/levelDaylight.hpp"
#include "prkos/level/levelInteriors.hpp"
#include "prkos/runtime/buildingScene.hpp"

#include <filesystem>
#include <functional>
#include <memory>
#include <optional>

namespace seedAndSprocket {
/// @brief Owns one level's document and everything generated from it.
class World {
public:
    /// @brief Load a Foundry level and generate its content.
    /// @param began Told of each stage before it begins, on the calling thread.
    /// @param counted Told how many rooms the level has, as soon as it is read.
    /// @throws std::runtime_error (or a subclass) when the file is missing, malformed or unsupported.
    explicit World(const std::filesystem::path& levelFile, const std::function<void(LoadStage)>& began = {},
                   const std::function<void(std::size_t)>& counted = {});

    /// @return The generated terrain of the level, or null when it has none. Draw it; for collision
    /// use ground(), which has the buildings set in.
    const std::shared_ptr<const prkos::LevelTerrain>& terrain() const {
        return generatedTerrain;
    }
    /// Distance from a building's front to the inner face of its rear wall, in metres.
    double buildingDepthM() const {
        return document.buildingStyle.depthM;
    }
    /// The authored rooms of the buildings.
    const std::vector<prkos::buildings::Room>& rooms() const {
        return document.buildingRooms;
    }
    /// The authored tunnels between them.
    const std::vector<prkos::buildings::Tunnel>& tunnels() const {
        return document.buildingTunnels;
    }
    /// @return The level's named points (`prkos::LevelPlace`).
    const std::vector<prkos::LevelPlace>& places() const {
        return document.places;
    }
    /// @return How the buildings are cast: how thick their walls are.
    const prkos::buildings::Style& style() const {
        return document.buildingStyle;
    }
    /// @return All that was authored: for tools that derive something of their own from it.
    const prkos::LevelDocument& authored() const {
        return document;
    }
    const prkos::LevelAtmosphere& atmosphere() const {
        return document.atmosphere;
    }
    /// @return The light of the lamps cast into the buildings.
    const std::vector<prkos::paint::Lamp>& fixtureLamps() const {
        return hungLamps;
    }
    /// @return Whether the designer had lamps cast into the rooms, burning or not: then the level is as dark
    /// as they leave it.
    bool hasFixtures() const {
        return !document.fixtures.empty();
    }
    /// @return The plan that lights the insides of the buildings (LevelInteriors::lighting); empty: none.
    const std::string& lightingPlan() const {
        return document.interiors.lighting;
    }
    /// @return The rooms and tunnels, measured, for a plan to hang its lights in.
    const std::vector<prkos::interiors::Space>& spaces() const {
        return measured;
    }
    /// @return The saved planting policy. Preview visibility never enters a level file.
    const prkos::LevelVegetation& vegetation() const {
        return document.vegetation;
    }
    /// @return The ground as characters meet it: the terrain's rock less what the buildings set into it take,
    /// with the buildings as cast and their floors.
    const prkos::BuiltGround& ground() const {
        return *builtGround;
    }
    /// @return The buildings as they are drawn, with what they take of the rock and leave on it.
    const prkos::paint::BuildingScene& buildings() const {
        return buildingScene;
    }
    /// @return How much of the sky and the sun reaches each point of the level: its dark caves. Given to the
    /// renderer with the rock, so that models are lit as the rock around them is.
    const std::shared_ptr<const prkos::geometry::Daylight>& daylight() const {
        return daylightMap;
    }
    /// @return How the level is seen: the view angle and sun of the rock and the buildings.
    const prkos::Perspective& perspective() const {
        return document.perspective;
    }
    /// @return The rectangle the level plays in, in metres (+Y down): all that was drawn and all that was
    /// cast from it (arena::levelExtent).
    prkos::Bounds bounds() const {
        return extent;
    }
    /// @return What the level file holds that this version does not know, by name: it is not in the world.
    const std::vector<std::string>& unknownFields() const {
        return document.retainedFields();
    }
    /// @return How long loading and generation took, in milliseconds.
    double loadMs() const {
        return loadMilliseconds;
    }

private:
    prkos::LevelDocument document;
    std::shared_ptr<const prkos::LevelTerrain> generatedTerrain;
    std::optional<prkos::BuiltGround> builtGround;
    prkos::paint::BuildingScene buildingScene;
    std::shared_ptr<const prkos::geometry::Daylight> daylightMap;
    std::vector<prkos::interiors::Space> measured;
    std::vector<prkos::paint::Lamp> hungLamps;
    prkos::Bounds extent{};
    double loadMilliseconds{};
};
} // namespace seedAndSprocket
