/// @file
/// @brief Internal to the buildings module: how a window's outline is divided, into cells or by ribs.
/// @details divide() gives the cells of a mosaic or a honeycomb. Centres are placed one by one, the largest
/// cells first, each where it lies furthest from the others for its size; a power diagram then divides the
/// outline, and over a few steps the weights move towards the wanted areas and the centres a little towards
/// the middle of their cells (never all the way: that would end in a regular lattice). A cell too narrow for
/// an opening goes and its neighbours take its place. At the end all borders are bent by one smooth
/// displacement of the plane, so two neighbours always share the same curve.
///
/// branchLines(), spanLines() and, in a roof, bandLines() give the centre lines of a panorama's ribs, as
/// Bézier curves between points on the rim and forks inside it. Every line ends on another or beyond the rim,
/// inside the frame.
#pragma once
#include "prkos/geometry/planeField.hpp"
#include <cstdint>
#include <span>
#include <vector>

namespace prkos::buildings::detail {
/// @brief Numbers in [0, 1) that follow from a seed alone (splitmix64).
class LayoutRandom {
public:
    explicit LayoutRandom(std::uint64_t seed) : state(seed) {}
    double next() {
        state += 0x9e3779b97f4a7c15ull;
        std::uint64_t z = state;
        z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
        z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
        return double((z ^ (z >> 31)) >> 11) * 0x1p-53;
    }
    /// Between -1 and 1.
    double around() {
        return 2 * next() - 1;
    }

private:
    std::uint64_t state;
};
/// @brief The inside of an outline as places standing for equal areas.
struct LayoutField {
    struct Node {
        WorldPoint at;
        double roomM; ///< How far from the outline it lies.
        double ease;  ///< How wanted the place is, 0 to 1.
    };
    std::vector<Node> nodes;
    double nodeM2{}; ///< The area one node stands for.
};
struct CellSettings {
    int count = 1;           ///< How many cells are wanted.
    double variety = 1;      ///< How unlike in size they are (Window::variety).
    double bend = 1;         ///< How far their borders bend (Window::organic).
    double stretch = 1;      ///< How much longer than high they are.
    double leastRadiusM = 0; ///< A cell holds a disc this large, or it goes.
};
/// The cells' outlines, clockwise on screen. They cover the outline they divide and run on past it.
using Cells = std::vector<Ring>;
Cells divide(const LayoutField& field, const CellSettings& settings, LayoutRandom& random);

/// @brief The centre line of a rib.
struct RibLine {
    std::vector<WorldPoint> points;
    bool branch{}; ///< It leaves another rib and is thinner.
};
/// A main rib across an opening with branches off it. `inside`: the signed distance to `rim` on `grid`.
/// @param leaveOut How many of its branches to leave out.
/// @return The lines, or none when a fork finds no place.
std::vector<RibLine> branchLines(const Ring& rim, const geometry::PlaneGrid& grid,
                                 std::span<const float> inside, double organic, int leaveOut,
                                 LayoutRandom& random);
/// A fork of ribs at either end of an opening, at one end only when it is short.
std::vector<RibLine> spanLines(const Ring& rim, const geometry::PlaneGrid& grid,
                               std::span<const float> inside, double organic, int leaveOut,
                               LayoutRandom& random);
/// Forks of ribs one after another along a low band, as a roof shows it, each the other way up than the last;
/// with `endsOnly` one at either end and the middle free. Sizes follow the height of the band.
std::vector<RibLine> bandLines(const Ring& rim, const geometry::PlaneGrid& grid,
                               std::span<const float> inside, double organic, bool endsOnly,
                               LayoutRandom& random);
/// @return How far every node lies from a line, exact up to `bandM`.
std::vector<float> lineDistance(std::span<const WorldPoint> line, const geometry::PlaneGrid& grid,
                                double bandM);
} // namespace prkos::buildings::detail
