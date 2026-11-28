#pragma once
/// @file
/// @brief Private grounded-land planning inputs. Geometry builders receive only the resolved contact rows.
#include "riot/terrain.hpp"
namespace riot::terrain::detail {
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
                                         Style style, double jitter, const Bearing* previous,
                                         const geology::ColumnInput* cachedShape,
                                         std::shared_ptr<const Mesh> cachedMesh,
                                         std::string* rejection = nullptr);
/// @return Whether a point is interior to a rendered support quad, in unprojected metres.
bool inSupport(const Mesh& mesh, WorldPoint point);
} // namespace riot::terrain::detail
