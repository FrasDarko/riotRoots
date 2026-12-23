// Water on Ochre rock. Trace the wet contours once in level metres, then sample the union
// of the nearby tapered segments on the rock itself, even across tile edges.
#pragma once
#include "prkos/procgen/terrain/scene.hpp"
#include "prkos/procgen/terrainPaint/ochre.hpp"

#include <unordered_map>
#include <vector>

namespace prkos::terrain::paint::moisture {
struct Segment {
    double x, y, dx, dy, inverseLengthSquared;
    double radius, dr, flow, df;
    int kind; // Front rock and the recessed wall have separate drainage.
};

struct Field {
    visual::WorldFrame frame;
    std::uint32_t seed{};
    double strength{};
    std::vector<Segment> segments;
    std::unordered_map<std::uint64_t, std::vector<std::uint32_t>> cells;
};

struct Sample {
    double damp{}, water{}, stain{}, glint{}, edge{};
};

Field prepare(const scene::Scene& scene, const ochre::Look& look, double strength);
Sample sample(const Field& field, double x, double y, int kind, double shelter, const ochre::Masks& rock,
              double pixelM, double strength);
void apply(Colour& colour, const Sample& wet);
} // namespace prkos::terrain::paint::moisture
