/// @file
/// @brief What an experiment grows over: shapes that stand in a level, and named places on them.
/// @code
///   Scene scene;
///   scene.add("hall", shapeOf(building, style));
///   const auto place = scene.near({54.6, -1.2, 3.8});        // the nearest surface, level metres
///   scene.anchors["P0"] = {*place, {1, 0, 0}, "below the window"};
/// @endcode
#pragma once
#include "prkos/geometry/shapes.hpp"
#include "prkos/rhizome/walk.hpp"
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace atlas::rhizome {
namespace rz = prkos::rhizome;
using prkos::rhizome::Vec3;

/// @brief A room or a tunnel of a building, by the part of the level it takes up.
struct Space {
    std::string id;
    prkos::Bounds bounds{};                ///< Of a room, its structure included.
    std::vector<prkos::WorldPoint> line{}; ///< Of a tunnel, instead.
    double reachM{};                       ///< So far from its line.
    bool holds(Vec3 at) const;
};
/// @brief A shape and what it is of.
struct NamedShape {
    std::string name;
    std::shared_ptr<const rz::Shape> shape;
    std::vector<std::u16string> platforms{}; ///< The owners among its patches that are platforms.
    std::vector<Space> spaces{};             ///< In the shape's frame, rooms first.
};
/// @brief A place an experiment starts from or wants to get to.
struct Anchor {
    rz::SurfaceRef at;
    Vec3 towards{}; ///< In the instance's frame.
    std::string what;
};
struct Scene {
    std::string id, title;
    std::string level; ///< The level file it was built from, below the assets; empty: made here.
    double rise = .17632698, frontM = 1. / 3; ///< How the view leans, and how much lower things are drawn.
    rz::Surfaces surfaces;
    struct Thing {
        std::string name;
        rz::Instance instance;
        std::vector<std::u16string> platforms{}; ///< As in NamedShape.
        std::vector<Space> spaces{};
        /// @return Whether a region is of a platform, not of the rooms it is cast into.
        bool ofPlatform(const rz::Region& region) const;
    };
    std::vector<Thing> things;
    std::map<std::string, Anchor, std::less<>> anchors;
    std::vector<std::string> missing; ///< Anchors its building should have had.

    rz::Instance add(NamedShape shape, const rz::Placement& where = {});
    rz::Instance find(std::string_view name) const;
    std::string nameOf(rz::Instance instance) const;
    /// @return What a patch is and of what: "floor of the platform gallery in propagation".
    std::string describe(rz::Instance instance, std::uint32_t patch) const;
    /// @return The id of the room or the tunnel a place is in, or whose wall it is on from outside; without
    /// one the name of the thing.
    std::string roomAt(const rz::SurfaceRef& at) const;
    /// @return Of a point of the instance's frame; empty: it is in none.
    std::string roomAt(rz::Instance instance, Vec3 at) const;
    const Anchor* anchor(std::string_view name) const;
    /// @return The nearest place of any thing, or of the one named, within `reachM` of the point `at` of the
    /// level.
    std::optional<rz::SurfaceRef> near(Vec3 at, double reachM = .1, std::string_view name = {}) const;
    /// @return Where a place lies in the level, and which way it faces.
    rz::Evaluation inLevel(const rz::SurfaceRef& at) const;
    /// @return Where something that lies there is drawn: level metres in the picture's plane.
    prkos::math::Vec2 drawn(Vec3 at) const {
        return {at.x, at.y - rise * at.z + frontM};
    }
    std::size_t bytes() const; ///< Of the shapes, each counted once.
};
} // namespace atlas::rhizome
