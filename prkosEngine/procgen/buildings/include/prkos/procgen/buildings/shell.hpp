/// @file
/// @brief The outside of a finished building as surfaces rather than triangles: how the faces running back
/// from its section are rounded, and the closed surface of the ribs in its windows.
/// @details extrude() draws a building for the eye: only what faces the viewer, in the order it hides itself.
/// Whatever moves over a building (prkos/rhizome) needs the same surface with its undersides and its backs,
/// and with its parts still told apart. These are the numbers extrude() draws with, not a copy of them.
///
/// @code
///   const auto rings = shellRings(building, style);       // one per ring of building.section, refined
///   const auto& ring = rings[0];
///   // Point k of the front's edge, and where the face that runs back from it begins:
///   auto front = along(ring.ring[k], ring.out[k], -ring.roundM[k]);  // at depth 0
///   double begins = ring.roundM[k];                                  // on ring.ring[k], this far back
///
///   for (const auto& window : building.windows)
///       for (const auto& frame : window.frames)
///           if (frame.roundM > 0) {                       // it has ribs
///               const auto ribs = RibSurface::of(window, frame);
///               double z = window.faceM + ribs.depth(ribs.at({x, y}));   // their front; the back mirrors it
///           }
/// @endcode
#pragma once
#include "prkos/geometry/planeField.hpp"
#include "prkos/procgen/buildings/buildings.hpp"
#include <span>
#include <vector>

namespace prkos::buildings {
/// The front's edge is a superellipse of this power in depth, drawn in so many steps; a cove and the edge of
/// a window are quarter circles in so many.
inline constexpr double shellRoundPower = 2.8;
inline constexpr int shellRoundSteps = 4, shellCoveSteps = 4, shellWindowSteps = 3;

/// @brief One ring of a building's section with the shape of the faces that run back from it.
struct ShellRing {
    Ring ring; ///< Solid on the right: SectionRing::ring with a few points more near the ends of long edges.
    std::vector<WorldPoint> out; ///< By point: the unit normal out of the solid, in the plane.
    /// By point: how far the front's edge is rounded, along the front and into the depth alike.
    std::vector<double> roundM;
    /// By point: how far the cove into the rear wall reaches there, in the plane and in depth alike. It fades
    /// to nothing where a smooth curve leads out of the building.
    std::vector<double> coveM;
    // By edge, from point k to k + 1:
    std::vector<bool> inner;            ///< It faces into the building.
    std::vector<bool> rear;             ///< A rear wall stands behind it, which its face meets in the cove.
    std::vector<double> depthM;         ///< How far back its face reaches.
    std::vector<std::int32_t> platform; ///< SectionRing::platform.
};
/// @return The rings of Building::section. Costs what extrude() spends on them.
std::vector<ShellRing> shellRings(const Building& building, const Style& style);

/// @brief The surface of the ribs of one window and of the frame they grow out of, at any place.
/// @details Between the openings of a panorama the ceramic is one surface over the plane of the wall: its
/// front lies `depth()` behind the wall's face, its back as far before the wall's outer face. It is found
/// from distances: how far a place lies from the nearest opening, from the frame, and how thick the rib is
/// there.
class RibSurface {
public:
    /// What the surface follows from at a place, metres.
    struct Place {
        double edge;   ///< How far it lies from the nearest opening, in the ceramic; negative in an opening.
        double inside; ///< How far from the frame's own opening, negative inside it.
        double half;   ///< Half the thickness of the ceramic round it.
    };
    struct Section {
        double depth, steep; ///< `steep`: by how much it deepens per metre away from the edge.
    };
    /// @param inside The distance to the frame's opening without its ribs, on `grid`.
    /// @param panes The openings between the ribs. @param wallM How thick the wall is.
    /// @param roundM How far the frame's edge curves back.
    RibSurface(const geometry::PlaneGrid& grid, std::vector<float> inside, std::span<const Ring> panes,
               double wallM, double roundM);
    /// @return The surface a finished window's ribs were cast from. @pre frame.roundM > 0.
    static RibSurface of(const CastWindow& window, const WindowFrame& frame);

    Place at(WorldPoint p) const;
    /// How far behind the wall's face the front lies `edge` metres from the edge of an opening.
    Section section(double edge, double inside, double half) const;
    double depth(const Place& p) const {
        return section(p.edge, p.inside, p.half).depth;
    }
    /// @return Where the edge of an opening lies, `inside` metres from the frame's: half way through the wall
    /// on a rib, nearer its face on the frame.
    double rim(double inside) const;
    /// @return How deep a rib is from its edge to its front, half its width being `half`, and over how far of
    /// that width it curves: away from the frame its section is a superellipse of power `ribPower`.
    double ribDepth(double half) const;
    static double ribReach(double half);
    static constexpr double ribPower = 2.5;
    /// So far from the frame's opening a rib still widens into the frame.
    static constexpr double rootM = .3;

    const geometry::PlaneGrid& grid() const {
        return grid_;
    }
    std::span<const float> edge() const {
        return edge_;
    }
    std::span<const float> inside() const {
        return inside_;
    }
    std::span<const float> half() const {
        return half_;
    }

private:
    geometry::PlaneGrid grid_;
    std::vector<float> inside_, edge_, half_;
    double wall_{}, round_{};
};
} // namespace prkos::buildings
