/// @file
/// @brief The line something left behind on surfaces: its points in the frames of what they lie on.
/// @details Points are kept in pages of one owner each, so that a building that moves takes its part of the
/// line along by its placement alone, and so that a page that does not change is never looked at again: its
/// revision stays. Where the line passes from one thing to another it ends on the first and begins anew on
/// the second at the same place; if the two part, nothing is drawn through the air between them.
///
/// @code
///   Trail trail(8192);
///   trail.append(instance, points);
///   for (const auto& page : trail.pages())
///       for (const auto& point : trail.pointsOf(page)) { ... }     // in the frame of page.owner
/// @endcode
#pragma once
#include "prkos/rhizome/walk.hpp"
#include <span>
#include <vector>

namespace prkos::rhizome {
struct TrailPoint {
    Point3 at{}, normal{};
    float alongM{}; ///< How far from the beginning of the line.
    std::uint32_t patch{};
};
struct TrailPage {
    static constexpr std::uint32_t capacity = 128;
    Instance owner{};
    std::uint32_t first{}, count{}; ///< Into the trail's points. Pages in a row on one owner share a point.
    Point3 low{}, high{};           ///< The box round them, in the owner's frame.
    std::uint32_t revision{};       ///< Changes with the page.
};

class Trail {
public:
    /// @param capacity The most points it ever holds: all memory is taken now.
    explicit Trail(std::size_t capacity = 8192);
    void clear();
    /// @return Whether so many more points fit.
    bool fits(std::size_t points) const;
    /// @brief Go on with the line on one owner. The first point repeats the last one, except where the owner
    /// is another.
    /// @param straight The points lie on a flat patch: what goes straight on takes no point of its own.
    /// @pre fits(points.size()).
    void append(Instance owner, std::span<const TrailPoint> points, bool straight);
    /// @brief Move everything on one owner to another that took its place.
    void rehome(Instance from, Instance to, std::span<const TrailPoint> points);

    std::span<const TrailPage> pages() const {
        return pages_;
    }
    std::span<const TrailPoint> points() const {
        return points_;
    }
    std::span<const TrailPoint> pointsOf(const TrailPage& page) const {
        return points().subspan(page.first, page.count);
    }
    std::size_t capacity() const {
        return capacity_;
    }
    double lengthM() const {
        return points_.empty() ? 0 : points_.back().alongM;
    }
    /// @return The place a length along the line, between two of its points; the page it lies on through
    /// `page`.
    TrailPoint at(double alongM, std::uint32_t* page = nullptr) const;
    /// @return Grows with every change.
    std::uint32_t revision() const {
        return revision_;
    }

private:
    TrailPage& open(Instance owner);
    void cover(TrailPage& page, const Point3& at);
    std::size_t capacity_{};
    std::vector<TrailPoint> points_;
    std::vector<TrailPage> pages_;
    std::uint32_t revision_{};
};
} // namespace prkos::rhizome
