/// @file
/// @brief The one gameplay plane of Aether and how its grids of different resolutions map onto it.
/// @details Every particle, source, obstacle and the medium belong to one plane. A point P of the world has
/// the plane coordinates `p = (dot(P - O, U), dot(P - O, V))` for the plane's origin O and orthonormal axes
/// U and V. In a 2D game such as Seed & Sprocket the world *is* that plane (`PlaneFrame{}`: U = x to the
/// right, V = y downwards, metres), so positions pass through unchanged.
///
/// Internal images (sharp sprites, soft sprites, density, velocity, emission, occlusion, light) have
/// different resolutions but cover rectangles of the same plane. `GridMap` converts between the plane and
/// one grid: `uv = (p - min) / (max - min)`, and the cell `i` has its centre at `(i + 0.5) / resolution`.
/// Row 0 is the top (smallest y), as in the textures of SDL's GPU API, so no axis is flipped anywhere.
///
/// @code
///   using namespace prkos::aether;
///   GridMap density{{-10, -6, 10, 6}, {480, 288}};
///   GridMap light{{-10, -6, 10, 6}, {512, 288}};
///   prkos::WorldPoint p{1.25, -0.5};
///   prkos::WorldPoint cell = density.toCells(p);       // continuous cell coordinates
///   prkos::WorldPoint back = light.toPlane(light.toCells(p));   // == p within rounding
/// @endcode
#pragma once
#include "prkos/aether/types.hpp"
#include "prkos/geometry/worldScale.hpp"
#include "prkos/math/vector.hpp"

namespace prkos::aether {
/// @brief Where the gameplay plane lies in a 3D world. The default is the plane of a 2D game itself.
struct PlaneFrame {
    math::Vec3 origin{};   ///< O, world metres.
    math::Vec3 u{1, 0, 0}; ///< U: the plane's x axis, unit length.
    math::Vec3 v{0, 1, 0}; ///< V: the plane's y axis (downwards on screen in this engine), unit length.

    /// @return The plane coordinates of a world point. Points off the plane are projected onto it: whether
    /// something belongs to the plane is decided by the caller's tag, never by this projection.
    WorldPoint toPlane(math::Vec3 world) const {
        const math::Vec3 d = world - origin;
        return {math::dot(d, u), math::dot(d, v)};
    }
    /// @return The world point of plane coordinates.
    math::Vec3 toWorld(WorldPoint p) const {
        return origin + u * p.x + v * p.y;
    }
    /// @return Whether U and V are unit length and perpendicular within `tolerance`.
    bool orthonormal(double tolerance = 1e-9) const;
};

/// @brief One grid laid over a rectangle of the plane.
/// @details `area` is the plane rectangle the whole grid covers (including any margin); `size` its cells.
/// A grid whose cells are not square is allowed but every grid Aether plans itself has square cells.
struct GridMap {
    PlaneRect area;
    GridSize size;

    /// @return Normalised texture coordinates of a plane point: (0, 0) is the top-left corner of `area`.
    WorldPoint toUv(WorldPoint p) const {
        return {(p.x - area.left) / area.width(), (p.y - area.top) / area.height()};
    }
    /// @return Continuous cell coordinates: cell (i, j) spans [i, i + 1) x [j, j + 1), its centre i + 0.5.
    WorldPoint toCells(WorldPoint p) const {
        const WorldPoint uv = toUv(p);
        return {uv.x * size.width, uv.y * size.height};
    }
    /// @return The plane point of continuous cell coordinates (the inverse of `toCells`).
    WorldPoint toPlane(WorldPoint cells) const {
        return {area.left + cells.x / size.width * area.width(),
                area.top + cells.y / size.height * area.height()};
    }
    /// @return The plane point at the centre of cell (i, j).
    WorldPoint cellCentre(int i, int j) const {
        return toPlane({i + .5, j + .5});
    }
    /// @return Metres per cell along x and along y.
    double cellWidth() const {
        return area.width() / size.width;
    }
    double cellHeight() const {
        return area.height() / size.height;
    }
    /// @return Whether the grid has cells and a rectangle to put them on.
    bool valid() const {
        return size.width > 0 && size.height > 0 && !area.empty();
    }
};

/// @brief A grid fixed in the plane: its cells keep their places as the view moves.
/// @details The rectangle a frame needs is rounded outwards to whole cells of a lattice through the plane's
/// origin. Moving the camera by less than a cell therefore moves no field; the part of a cell it did move is
/// `subcell`, which the composition uses to place the picture to the pixel. Two frames' lattices with the
/// same cell size share their cells, so a field can be carried over by a whole-cell shift (`shiftOf`).
struct LatticeGrid {
    GridMap map;                           ///< The grid of this frame.
    std::int64_t originI = 0, originJ = 0; ///< Lattice index of cell (0, 0), for shifting history.
    WorldPoint subcell{};                  ///< Where `wanted` begins inside the first cell, metres.
};

/// @brief Lay a lattice of square cells of `cellM` metres over at least `wanted`.
/// @pre `cellM > 0`, `wanted` not empty.
LatticeGrid snapToLattice(const PlaneRect& wanted, double cellM);

/// @brief Place a grid of a fixed `size` on the lattice of `cellM`, centred on `wanted` as nearly as whole
/// cells allow. This is the form the GPU targets use: their textures keep their size while the view moves.
/// @pre `cellM > 0`, `size` not empty.
LatticeGrid placeOnLattice(const PlaneRect& wanted, GridSize size, double cellM);

/// @return `metres` rounded to the nearest step of a ladder of half octaves (..., 1/2, 1/sqrt 2, 1, ...
/// centimetres times powers of sqrt 2): cell sizes taken from a zooming view change only every 41 %.
double cellLadder(double metres);

/// @brief A whole-cell offset between two grids of one lattice.
struct CellShift {
    std::int64_t dx = 0, dy = 0;
};
/// @return The cell of `after` that holds what was cell (0, 0) of `before`: carry a field over by reading
/// `before(i, j)` into `after(i + dx, j + dy)`. Meaningful only for grids of the same `cellM`.
CellShift shiftOf(const LatticeGrid& before, const LatticeGrid& after);
} // namespace prkos::aether
