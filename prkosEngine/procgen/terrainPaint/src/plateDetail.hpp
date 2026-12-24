// One unfolded surface per walk plate. The front lip is v = 0, including on a ramp.
// Upright rock shares the plate's fine fractures, measured in the frame of the bedding.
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
    double left{}, strength{}, microcracks{};
    bool lower{};
    bool cracksOnly{};                         // The ground strip keeps its own rock, edges and bedding.
    std::vector<double> lip;                   // Height at each whole unit along the plate.
    std::vector<double> offset;                // How far the deeper beds diverge from the lip.
    std::vector<double> beds;                  // Bottom of each bed in the unfolded surface.
    std::vector<std::vector<Fracture>> strips; // Short lists of nearby segments along x.
};

struct Sample {
    double du{}, dv{}; // Height gradients in the surface's tangent plane.
    double value = 1;
    double mineral{}; // Share of the underlying rock in the surface pigment.
};

struct Edge {
    double distance, x, y; // Front outline distance and unit direction into the plate.
};

Plate preparePlate(const scene::Prism& prism, const scene::Scene& scene, const PlateDetail& settings);
Sample wallCracks(const visual::BedSample& bed, double pixelM, double strength, double jointM,
                  double hardness);
Sample sample(const Plate& plate, double x, double y, double depth, bool top, double scale,
              const Projection& projection, Edge edge);
} // namespace prkos::terrain::paint::sediment
