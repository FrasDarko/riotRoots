// The painters behind paint(): one per kind, each given a recipe whose numbers are complete.
#pragma once
#include "prkos/procgen/backdrops/backdrops.hpp"

namespace prkos::backdrops {
/// A recipe's numbers with the usual values filled in.
class Numbers {
public:
    Numbers(const Kind& kind, const Recipe& recipe) : kind_(kind), recipe_(recipe) {}
    float operator[](std::string_view name) const;

private:
    const Kind& kind_;
    const Recipe& recipe_;
};
/// Store a value of 0 to 1 with a grain of less than a step, so that soft gradients show no bands.
void put(Picture& picture, int x, int y, float r, float g, float b, float a);

void paintStars(Picture& picture, std::uint32_t seed, const Numbers& n);
void paintNebula(Picture& picture, std::uint32_t seed, const Numbers& n);
void paintGalaxy(Picture& picture, std::uint32_t seed, const Numbers& n);
void paintStar(Picture& picture, std::uint32_t seed, const Numbers& n);
void paintClouds(Picture& picture, std::uint32_t seed, const Numbers& n);
void paintMountains(Picture& picture, std::uint32_t seed, const Numbers& n);
} // namespace prkos::backdrops
