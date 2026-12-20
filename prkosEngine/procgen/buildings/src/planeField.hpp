/// @file
/// @brief Internal to the buildings module: fields sampled on a square grid in the level's plane, for shapes
/// that are found by distance: the supports' surface (supportSurface.cpp) and the windows (windows.cpp).
/// @details A distance field is exact where it says so: every node near a ring knows its distance to the
/// ring's edges themselves, not to other nodes. contoursOf() turns a level of a field back into rings, so
/// moving an outline inwards or outwards by so many metres is: its field, then the contour at that level.
///
/// @code
///   const PlaneGrid grid = gridOver({0, 4, -3, 0}, .03, .5);
///   const auto field = distanceField(rings, grid, .4);       // negative inside, exact up to 0.4 m
///   const auto eroded = contoursOf(field, grid, -.2);        // the same shape 0.2 m smaller all round
/// @endcode
#pragma once
#include "prkos/geometry/shapes.hpp"
#include <algorithm>
#include <cmath>
#include <span>
#include <vector>

namespace prkos::buildings::detail {
/// @brief Where the nodes of a field lie.
struct PlaneGrid {
    double left{}, top{}, cell{};
    int nx{}, ny{};
    size_t count() const {
        return size_t(nx) * size_t(ny);
    }
    size_t at(int i, int j) const {
        return size_t(j) * size_t(nx) + size_t(i);
    }
    WorldPoint point(int i, int j) const {
        return {left + i * cell, top + j * cell};
    }
    WorldPoint point(size_t k) const {
        return point(int(k % size_t(nx)), int(k / size_t(nx)));
    }
    /// A field at any point inside the grid, linear between its nodes.
    double sample(std::span<const float> field, WorldPoint p) const {
        const double fx = std::clamp((p.x - left) / cell, 0., nx - 1.001),
                     fy = std::clamp((p.y - top) / cell, 0., ny - 1.001);
        const int i = int(fx), j = int(fy);
        const double u = fx - i, v = fy - j;
        return (1 - v) * ((1 - u) * field[at(i, j)] + u * field[at(i + 1, j)]) +
               v * ((1 - u) * field[at(i, j + 1)] + u * field[at(i + 1, j + 1)]);
    }
};
/// @return A grid over a box and `margin` metres round it.
PlaneGrid gridOver(const Bounds& box, double cell, double margin);
/// How the rings of a shape are read.
enum class Fill {
    NonZero, ///< Inside where they wind round a point.
    EvenOdd, ///< Inside where they enclose it an odd number of times.
};
/// @return The signed distance to the rings at every node: negative inside, exact within `bandM` of them and
/// that far, with the right sign, everywhere else.
std::vector<float> distanceField(std::span<const Ring> rings, const PlaneGrid& grid, double bandM,
                                 Fill fill = Fill::NonZero);
/// @return The rings round where the field is below `level`, that side on the right of each: outlines
/// clockwise on screen, holes the other way. Points lie on the grid's lines, between two nodes by the
/// field's values there. What reaches the grid's border is closed along it.
std::vector<Ring> contoursOf(std::span<const float> field, const PlaneGrid& grid, double level);
/// @return The ring with its points `stepM` apart, as near as makes them even all round.
Ring evenly(const Ring& ring, double stepM);
/// @return The ring without the points that lie at most `offM` from the line between those that stay.
Ring thinned(const Ring& ring, double offM);
/// @return The area inside a ring, positive when it runs clockwise on screen.
double ringArea(const Ring& ring);
} // namespace prkos::buildings::detail
