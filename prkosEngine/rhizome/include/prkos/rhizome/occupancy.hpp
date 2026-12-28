/// @file
/// @brief How much of a plant's lines lies where: the length grown in every small cell of its surfaces.
/// @details A cell is a cube of `cellH` heights in the frame of what it lies on, told apart by the instance,
/// the region of its surface and which of six ways that surface faces. So a wall of several patches counts as
/// one, the two faces of a thin wall never as the same, and a rib has four sides that close round it without
/// a seam. What moves takes its cells along; what is replaced leaves its own behind, since its generation is
/// another.
///
/// Lengths are counted, not points: a rounding with many points is no fuller than a wall with few. A line
/// that crosses a cell once is no crowd; four times its width are (fullness()).
///
/// The table has a fixed size. When it is full what is known stays known, new cells count as empty, and
/// overflowed() says so.
///
/// @code
///   Occupancy cells;
///   cells.reserve(1.75);                                        // allocates; nothing below does
///   cells.add(tip.instance, region, from, to, normal, lengthM); // a piece of a line, over as many cells as
///   it crosses cells.fullness(tip.instance, region, ahead, normal);        // 0 to 1
/// @endcode
#pragma once
#include "prkos/rhizome/walk.hpp"
#include <algorithm>
#include <cstdint>
#include <vector>

namespace prkos::rhizome {
class Occupancy {
public:
    static constexpr double cellH = .20;
    /// Slots of the table, a power of two, and how many of them are ever used.
    static constexpr std::size_t slots = 16384, most = slots / 4 * 3;

    /// @brief Take the memory, once, and begin anew for something of a height.
    void reserve(double heightM);
    bool reserved() const {
        return !slots_.empty();
    }
    void clear();
    double cellM() const {
        return cellM_;
    }

    /// @brief A straight piece of a line. @param normal Of the surface, of about length 1 or 2.
    /// @param lengthM What it counts, shared out among its cells: over the surface it may be longer than
    /// straight.
    void add(Instance instance, std::uint32_t region, Vec3 from, Vec3 to, Vec3 normal, double lengthM);
    /// @return The length in the cell of a place. 0 where nothing was counted.
    double lengthAt(Instance instance, std::uint32_t region, Vec3 at, Vec3 normal) const;
    /// @return How full it is: 0 up to one width of a cell, 1 from four on.
    double fullness(Instance instance, std::uint32_t region, Vec3 at, Vec3 normal) const {
        return fullnessOf(lengthAt(instance, region, at, normal));
    }
    double fullnessOf(double lengthM) const {
        return std::clamp((lengthM - cellM_) / (3 * cellM_), 0., 1.);
    }

    std::size_t used() const {
        return used_;
    }
    bool overflowed() const { ///< Something was not counted for want of room.
        return overflowed_;
    }
    std::size_t bytes() const { ///< Empty slots and keys included.
        return slots_.capacity() * sizeof(Slot);
    }
    double lengthM() const; ///< Of all cells together.
    /// @return What lies in cells beyond their first width, metres: how much was grown over again.
    double repeatedM() const;
    /// @return Whether something it counted on is no longer there.
    bool orphaned(const Surfaces& surfaces) const;

private:
    struct Slot {
        std::uint64_t cell{};
        Instance instance{}; ///< Of index `none`: free.
        float lengthM{};
    };
    std::uint64_t cellOf(std::uint32_t region, Vec3 at, Vec3 normal) const;
    std::size_t find(Instance instance, std::uint64_t cell) const;
    void put(Instance instance, std::uint64_t cell, double lengthM);

    std::vector<Slot> slots_;
    std::vector<Instance> owners_;
    std::size_t used_{};
    double cellM_ = cellH * 1.75;
    bool overflowed_{};
};
} // namespace prkos::rhizome
