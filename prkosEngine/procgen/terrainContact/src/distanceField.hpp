// The distance to the joints along a surface laid flat (private).
#pragma once
#include <cstdint>
#include <span>
#include <vector>

namespace prkos::terrainContact {
/// A surface laid flat: cell (i, j) lies at (u[i], v[j]) metres, so that lengths on the plane are lengths on
/// the surface. Cells that are no part of the surface (air, a hole, another wall) are not valid.
struct Chart {
    std::vector<double> u, v;
    std::vector<std::uint8_t> valid; ///< Row by row.
    /// How high each column lies (metres, up), when only what lies no higher than the joint is to be reached
    /// (fieldOf's `climbM`); empty when it does not matter.
    std::vector<double> height;
    int columns() const {
        return int(u.size());
    }
    int rows() const {
        return int(v.size());
    }
    size_t index(int i, int j) const {
        return size_t(j) * u.size() + size_t(i);
    }
};
/// A stretch of a joint on that plane. `baseM`: how far from the joint itself it already is. Of two equally
/// near the one with the lower `order` counts.
struct Seed {
    double u0, v0, u1, v1;
    double baseM;
    std::uint64_t order;
    int id; ///< What it stands for; what a cell remembers.
};
/// The nearest joint of a cell: `seed` -1 where none is within reach; `share` of the way along it.
struct Nearest {
    float distanceM{1e9f};
    int seed{-1}; ///< Index into the seeds.
    float share{};
};
/// @brief The distance from every valid cell to the nearest seed along the surface, up to `reachM`.
/// @details A bounded many-source Dijkstra over the eight neighbours of a cell, never cutting the corner of
/// something that is no surface. Where the straight line to the point of the joint lies on the surface the
/// distance is that line's, exact; round an obstacle it is the length of the path.
/// @param climbM With Chart::height: the most a path may climb on its way, summed.
std::vector<Nearest> fieldOf(const Chart& chart, std::span<const Seed> seeds, double reachM,
                             double climbM = 1e9);
} // namespace prkos::terrainContact
