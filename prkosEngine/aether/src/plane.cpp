#include "prkos/aether/plane.hpp"

#include <cmath>

namespace prkos::aether {
bool PlaneFrame::orthonormal(double tolerance) const {
    return std::abs(math::dot(u, u) - 1) <= tolerance && std::abs(math::dot(v, v) - 1) <= tolerance &&
           std::abs(math::dot(u, v)) <= tolerance;
}

LatticeGrid snapToLattice(const PlaneRect& wanted, double cellM) {
    // Indices of the lattice cells that hold the wanted corners. floor() keeps the lattice the same for
    // negative coordinates; the far corner is rounded up so the whole wanted rectangle is covered.
    const auto i0 = std::int64_t(std::floor(wanted.left / cellM));
    const auto j0 = std::int64_t(std::floor(wanted.top / cellM));
    const auto i1 = std::int64_t(std::ceil(wanted.right / cellM));
    const auto j1 = std::int64_t(std::ceil(wanted.bottom / cellM));
    LatticeGrid grid;
    grid.originI = i0;
    grid.originJ = j0;
    grid.map.area = {double(i0) * cellM, double(j0) * cellM, double(i1) * cellM, double(j1) * cellM};
    grid.map.size = {int(i1 - i0 > 0 ? i1 - i0 : 1), int(j1 - j0 > 0 ? j1 - j0 : 1)};
    grid.subcell = {wanted.left - grid.map.area.left, wanted.top - grid.map.area.top};
    return grid;
}

LatticeGrid placeOnLattice(const PlaneRect& wanted, GridSize size, double cellM) {
    const double cx = (wanted.left + wanted.right) / 2, cy = (wanted.top + wanted.bottom) / 2;
    const auto i0 = std::int64_t(std::floor(cx / cellM)) - size.width / 2;
    const auto j0 = std::int64_t(std::floor(cy / cellM)) - size.height / 2;
    LatticeGrid grid;
    grid.originI = i0;
    grid.originJ = j0;
    grid.map.size = size;
    grid.map.area = {double(i0) * cellM, double(j0) * cellM, double(i0 + size.width) * cellM,
                     double(j0 + size.height) * cellM};
    grid.subcell = {wanted.left - grid.map.area.left, wanted.top - grid.map.area.top};
    return grid;
}

double cellLadder(double metres) {
    if (!(metres > 0)) {
        return .01;
    }
    // Steps of sqrt 2 from one centimetre: k = round(2 log2(m / 0.01)).
    const double k = std::round(2 * std::log2(metres / .01));
    return .01 * std::exp2(k / 2);
}

CellShift shiftOf(const LatticeGrid& before, const LatticeGrid& after) {
    return {before.originI - after.originI, before.originJ - after.originJ};
}
} // namespace prkos::aether
