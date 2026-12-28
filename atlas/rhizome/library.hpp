/// @file
/// @brief The scenes RHIZOME is tested in, S0 to S5, with their anchors, and what they are held against.
/// @details A scene is made once and handed out as a copy: the shapes are shared, where they stand and what
/// is shut is the copy's own, so that no case sees what another did.
///
///   S0  known by formula: a wall, one with a hole, inner and outer corners, sharp and round, a bar, a cone
///   S1  the greenhouse of assets/levels/examples, as cast: "tall-house" with its window
///   S2  two rooms with a lintel, jambs and a flap that hangs in the opening; "narrow": only over the flap
///   S3  two pieces of a corridor that touch
///   S4  what must not work: surfaces close to each other, a hair-thin rib, broken triangles and joints
///   S5  a long row of the same, for growth without an end
///
/// @code
///   const Library library(assetRoot);
///   auto scene = library.make("S1");                  // std::shared_ptr<Scene>
///   scene->anchor("P0");                              // the parapet under the middle joint
///   library.reference("tall-house")->nearest(p, n);
/// @endcode
#pragma once
#include "atlas/rhizome/presets.hpp"
#include "atlas/rhizome/reference.hpp"
#include "atlas/rhizome/scene.hpp"
#include "prkos/level/levelDocument.hpp"
#include "prkos/level/levelTerrain.hpp"
#include <filesystem>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

namespace atlas::rhizome {
class Library {
public:
    /// @param assets The folder with `levels` and `rhizome` in it. @throws std::runtime_error without
    /// presets.
    explicit Library(std::filesystem::path assets);

    /// @throws CannotRun for a scene that can not be made, with the reason.
    std::shared_ptr<Scene> make(std::string_view id) const;
    /// @return The cast building of that name in S1; null: there is none.
    std::shared_ptr<const Reference> reference(std::string_view building) const;
    /// @return What S1's building of that name was cast as; null: there is none.
    const prkos::buildings::Building* cast(std::string_view building) const;
    /// @brief S1's room cast anew with other windows, or with glass in them. Not kept.
    struct Recast {
        NamedShape shape;
        std::shared_ptr<const Reference> reference;
        prkos::buildings::Building building;
        double rise{};
    };
    Recast recast(std::uint32_t seed, bool glazed = false) const;
    static constexpr std::string_view mainRoom = "tall-house"; ///< The building of S1 the anchors lie on.

    const Presets& presets() const {
        return presets_;
    }
    const std::filesystem::path& assets() const {
        return assets_;
    }
    /// @brief Put a level's own buildings in the place of S1, to try the tests that suit any. Null: S1 again.
    void examine(std::shared_ptr<const Scene> current);
    bool examining() const {
        return bool(current_);
    }
    static std::uint64_t geometryOf(const Scene& scene);
    static std::span<const std::string_view> ids();

private:
    struct Cast {
        prkos::LevelDocument document;
        std::shared_ptr<const prkos::LevelTerrain> terrain;
        std::vector<prkos::buildings::Building> buildings;
    };
    const Cast& greenhouse() const;
    std::shared_ptr<Scene> known() const;
    std::shared_ptr<Scene> real() const;
    std::shared_ptr<Scene> rooms() const;
    std::shared_ptr<Scene> corridor() const;
    std::shared_ptr<Scene> broken() const;
    std::shared_ptr<Scene> endless() const;

    std::filesystem::path assets_;
    Presets presets_;
    std::shared_ptr<const Scene> current_;
    mutable std::recursive_mutex lock_;
    mutable std::map<std::string, std::shared_ptr<const Scene>, std::less<>> made_;
    mutable std::unique_ptr<Cast> cast_;
    mutable std::map<std::string, std::shared_ptr<const Reference>, std::less<>> references_;
};
/// @brief Name the places of a scene like S1: P0 to P8 (docs of the tests), from what its patches are to each
/// other and never by their numbers. What it lacks goes to Scene::missing.
void findAnchors(Scene& scene, std::string_view building);
} // namespace atlas::rhizome
