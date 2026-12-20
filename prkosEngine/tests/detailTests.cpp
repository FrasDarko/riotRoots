// The resolution terrain tiles are painted at for a camera and a detail (prkos/render/detail.hpp).
#include "prkos/render/detail.hpp"

#include <cmath>
#include <cstdio>
#include <stdexcept>

namespace {
using namespace prkos::paint;
void require(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}
/// The camera's pixels per metre decide what terrain tiles are painted at, and with it how far the painter
/// fades the rock's details: at Full within a factor of 1.43 of the screen for every scale a level is drawn
/// at, coarser by the detail asked for, and never coarser as the camera comes closer.
void tileLevels() {
    constexpr double unitsPerMetre = 24;
    int before = coarsestTileLevel;
    double logSum = 0;
    int count = 0;
    for (double pxPerMetre = 16; pxPerMetre <= 80; pxPerMetre *= 1.01) {
        const double screen = pxPerMetre / unitsPerMetre;
        const int level = terrainTileLevel(screen, Detail::Full);
        const double ratio = tilePixelsPerUnit(level) / screen;
        require(ratio >= .7 && ratio < 1.4001, "Terrain tiles are not at the screen's resolution");
        require(level >= before, "Terrain tiles become coarser as the camera comes closer");
        require(terrainTileLevel(screen, Detail::Half) == level - 1 &&
                    terrainTileLevel(screen, Detail::Quarter) == level - 2,
                "The detail does not halve the resolution of the tiles");
        before = level;
        logSum += std::log2(ratio);
        ++count;
    }
    require(std::abs(logSum / count) < .15, "Terrain tiles are finer or coarser than the screen on average");
    require(terrainTileLevel(1e-3, Detail::Full) == coarsestTileLevel &&
                terrainTileLevel(1e3, Detail::Full) == finestTileLevel,
            "The tile levels have no end");
}
} // namespace
int main() {
    try {
        tileLevels();
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
    return 0;
}
