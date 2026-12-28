/// @file
/// @brief What the lines of a plant lie on, measured: how much of them on what, and how much over itself.
/// @details For comparing two plants, best at the same length: a longer one always covers itself more. It
/// reads every point there is, so it is asked for now and then and never by what grows.
///
/// @code
///   const auto cover = coverOf(experiment.plant(), experiment.scene().surfaces);
///   cover.share(rz::Exposure::RearWall);      // of all its length, 0 to 1
///   cover.again();                            // likewise: beyond once across every small cell
/// @endcode
#pragma once
#include "prkos/rhizome/plant.hpp"
#include <array>
#include <vector>

namespace atlas::rhizome {
namespace rz = prkos::rhizome;
struct Cover {
    double lengthM{};                            ///< Of all branches, the main stem included.
    std::array<double, rz::exposureCount> onM{}; ///< Of that, by what it lies on.
    double repeatedM{};                          ///< Beyond the first width of each cell (rz::Occupancy).
    std::size_t cells{};                         ///< It lies in so many.
    bool overflowed{};                           ///< There were more: `repeatedM` is too small.
    double share(rz::Exposure what) const {
        return lengthM > 0 ? onM[std::size_t(what)] / lengthM : 0;
    }
    double again() const {
        return lengthM > 0 ? repeatedM / lengthM : 0;
    }
};
/// @brief What of the plant lies on things that are gone is left out.
Cover coverOf(const rz::Plant& plant, const rz::Surfaces& surfaces);
/// @return The length of all branches, metres.
double lengthOf(const rz::Plant& plant);

/// @return By instance index and patch: whether something that grows gets there from a place, over what is
/// open.
std::vector<std::vector<bool>> reachable(const rz::Surfaces& surfaces, const rz::SurfaceRef& from);
} // namespace atlas::rhizome
