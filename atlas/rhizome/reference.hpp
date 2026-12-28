/// @file
/// @brief The outside of a cast building, found without prkos::rhizome: what its description is held against.
/// @details Three sources, none of which the description of surfaces is made of: the triangles the game draws
/// the building from (prkos::buildings::extrude), the ribs of its windows with their mirrored backs and the
/// edges of their openings, and the section of the building for what the view never shows, such as ceilings.
///
/// @code
///   const Reference cast(building, style, perspective);
///   const auto found = cast.nearest(point, normal);
///   if (found.covered) { found.distanceM; found.outM; }     // else nothing is known there: not a success
/// @endcode
#pragma once
#include "prkos/geometry/perspective.hpp"
#include "prkos/math/vector.hpp"
#include "prkos/procgen/buildings/buildings.hpp"
#include <cstdint>
#include <vector>

namespace atlas::rhizome {
class Reference {
public:
    using Vec3 = prkos::math::Vec3;
    Reference(const prkos::buildings::Building& building, const prkos::buildings::Style& style,
              const prkos::Perspective& view);
    struct Found {
        bool covered{};     ///< Off: no surface that faces this way is known within reach.
        double distanceM{}; ///< To the nearest one.
        double outM{};      ///< How far outside of it the point lies; negative: inside the ceramic.
    };
    /// @param point In the building's frame: x right, y down, z away. @param normal Out of the surface.
    Found nearest(Vec3 point, Vec3 normal) const;
    /// @brief One of its triangles: for looking from the cast to what describes it.
    struct Sample {
        Vec3 at{}, normal{};
        double areaM2{};
    };
    std::size_t triangles() const {
        return faces_.size();
    }
    Sample triangle(std::size_t k) const;
    /// @return How far a point lies inside an opening of a window, between the faces of its wall, where there
    /// is glass or nothing at all; 0: it lies in none.
    double inOpeningM(Vec3 point) const;
    struct Opening {
        std::vector<prkos::math::Vec2> ring; ///< Where it is narrowest: at the glass.
        double faceM{}, backM{};
        bool glazed{};
    };
    const std::vector<Opening>& openings() const {
        return openings_;
    }
    static constexpr double reachM = .12;

private:
    struct Face {
        Vec3 a, b, c, normal;
    };
    struct Edge {
        Vec3 a, b, normal; ///< In the plane, z 0.
        double depthM{};
    };
    void add(Vec3 a, Vec3 b, Vec3 c, Vec3 normal);
    void index();
    std::int64_t cellOf(double x, double y) const;
    static constexpr double cellM = .25;
    std::vector<Face> faces_;
    std::vector<Edge> edges_;
    std::vector<Opening> openings_;
    double left_{}, top_{}, depth_{}; ///< `depth_`: where the rear walls stand.
    std::int64_t columns_{}, rows_{};
    std::vector<std::uint32_t> first_, inCell_; ///< Faces by cell of the plane, then edges.
    std::vector<std::uint32_t> firstEdge_, edgeInCell_;
};
} // namespace atlas::rhizome
