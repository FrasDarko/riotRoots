#pragma once
/// @file
/// @brief Private grounded-land planning inputs. Geometry builders receive only the resolved contact rows.
#include "riot/procgen/legacyTerrain/terrain.hpp"
namespace riot::legacyTerrain::detail {
/// @brief Normalized metric route and its sparse horizontal neighbourhood, valid for one update.
struct Profile {
    const Route* route;
    std::vector<WorldPoint> points;
    double left{}, right{}, low{};
    std::vector<size_t> neighbours;
    std::vector<organic::Bounds> spaces;
    std::vector<const organic::Reservation*>
        nearReservations{}; ///< Borrowed across the maximum support sweep.
};
/// @return Borrowed local samples including bracketing vertices of a monotone route.
std::span<const WorldPoint> interval(const std::vector<WorldPoint>& points, double left, double right);
/// @return Whether positive-area support may enter this protected box.
bool obstructs(const Mesh& column, const organic::Bounds& box);
/// @brief Check the generated member against clearance of intervening authored routes.
bool protectsOtherRoutes(const Mesh& mesh, const Profile& self, const Profile& parent,
                         const std::vector<Profile>& profiles);
/// @brief Exact candidate-selection dependencies, including rejected alternatives and obstacle profiles.
/// @details A weak mesh identity represents available trunk geometry without retaining retired meshes.
/// Local sample runs share one contiguous buffer and each neighbour records its run length.
struct BearingContext {
    struct Neighbour {
        organic::Id owner, root;
        double left, right;
        size_t samples;
        std::weak_ptr<const Mesh> trunk;
        bool operator==(const Neighbour& other) const;
    };
    Style style;
    std::uint32_t seed;
    std::vector<WorldPoint> coordinates;
    size_t ownerSamples;
    std::vector<Neighbour> neighbours;
    std::vector<organic::Bounds> obstacles;
    Variation study = Variation::Baseline;
    bool operator==(const BearingContext&) const = default;
};
/// @brief Record exact inputs visible to candidate ranking at the current step of the grounding pass.
BearingContext bearingContext(const Profile& route, const std::vector<Profile>& profiles,
                              const std::map<organic::Id, Decision>& grounded,
                              const std::map<organic::Id, std::shared_ptr<const Mesh>>& supports, Style style,
                              std::uint32_t seed);
/// @brief One candidate whose continuously joined support strips reached both contact points.
struct SeatedBearing {
    Bearing connection;
    geology::ColumnInput shape;
    std::shared_ptr<const Mesh> mesh;
};
/// @brief Seek a first or complementary geological bearing within six metres of the route extent.
/// @details Only previously grounded receivers participate. The optional previous connection sets
/// minimum crown separation. On failure, rejection may receive a receiver, clearance or contact diagnostic.
/// Cached geometry is borrowed for comparison and retained by shared ownership.
std::optional<SeatedBearing> seatBearing(const Profile& route, const std::vector<Profile>& profiles,
                                         const std::map<organic::Id, Decision>& grounded,
                                         const std::map<organic::Id, std::shared_ptr<const Mesh>>& supports,
                                         Style style, double jitter, Variation study, const Bearing* previous,
                                         const geology::ColumnInput* cachedShape,
                                         std::shared_ptr<const Mesh> cachedMesh,
                                         std::string* rejection = nullptr);
/// @return Whether a point is interior to a rendered support quad, in unprojected metres.
bool inSupport(const Mesh& mesh, WorldPoint point);
} // namespace riot::legacyTerrain::detail
