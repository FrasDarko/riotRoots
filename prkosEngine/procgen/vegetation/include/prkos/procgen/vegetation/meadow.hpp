/// @file
/// @brief Compose a painted meadow in local arc and depth, in metres.
/// @code
///   patch.meadow.zones = garden.meadow;
///   patch.meadow.seed = seed;
///   patch.rebuild();
///   auto rows = prkos::vegetation::composeMeadow(patch, support, garden.library);
/// @endcode
#pragma once
#include <cstdint>
#include <vector>

namespace prkos::grass {
struct Patch;
}
namespace prkos::vegetation {
struct Surface;
struct Library;

/// @brief A stretch starting at a local arc. Height is relative to the grass profile.
/// Weights are in garden order. Adjacent stretches blend on both sides of their boundary.
struct MeadowZone {
    double start{}, height{}, density{}, bloom{}, warmth{};
    std::vector<double> weights;
};

/// @brief Continuous values shared by the undergrowth, crowns and flower groups.
struct MeadowSample {
    double height, density, vigour, bloom, warmth;
};

/// @brief A garden recipe bound to one bed. Empty zones leave authored grass unchanged.
struct Meadow {
    std::vector<MeadowZone> zones;
    std::uint32_t seed{};
    double density = 1, moisture = .65;
    /// @brief Evaluate only during preparation. Depth is the fraction from front to back.
    MeadowSample sample(double arc, double depth) const;
};

/// @brief Project, fit and thin flower groups on the finished grass mask.
/// The support has terrain clearance and exclusions, with the same arc origin as the bed.
/// Returns rear and foreground supports with sites in ascending arc order.
std::vector<Surface> composeMeadow(const grass::Patch& patch, const Surface& support, const Library& library);
} // namespace prkos::vegetation
