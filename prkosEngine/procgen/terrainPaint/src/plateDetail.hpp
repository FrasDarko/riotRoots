// One unfolded surface per walk plate. Negative v runs back over the top, positive v down the face.
// The front lip is always v = 0, including on a ramp. Distances are in terrain units.
#pragma once
#include "prkos/procgen/terrainPaint/painter.hpp"

namespace prkos::terrain::paint::sediment {
struct Fracture {
    double x, v, dx, dv, inverseLengthSquared;
    double startWidth, endWidth;
    std::size_t bed; // Includes a turn along the boundary where this fracture stops.
};

struct Plate {
    std::uint32_t seed{};
    double left{}, strength{}, deposits{}, microcracks{}, flaking{};
    bool lower{};
    std::vector<double> lip;                   // Height at each whole unit along the plate.
    std::vector<double> offset;                // How far the deeper beds diverge from the lip.
    std::vector<double> beds;                  // Bottom of each bed in the unfolded surface.
    std::vector<std::vector<Fracture>> strips; // Short lists of nearby segments along x.
};

struct Deposit {
    double dust{}, soil{}, wet{}, stone{}; // Visible shares. Wet is the damp part of soil.
};

struct Sample {
    double du{}, dv{}; // Height gradients in the surface's tangent plane.
    double value = 1;
    double mineral{}; // Share of the underlying rock in the walk plate's pigment.
    Deposit deposit;
};

struct Edge {
    double distance, x, y; // Front outline distance and unit direction into the plate.
    double belowCap = -1;  // Distance below a visible overhang on the recessed course.
};

Plate preparePlate(const scene::Prism& prism, const scene::Scene& scene, const PlateDetail& settings);
Sample sample(const Plate& plate, double x, double y, double depth, bool top, double scale,
              const Projection& projection, Edge edge);
} // namespace prkos::terrain::paint::sediment
