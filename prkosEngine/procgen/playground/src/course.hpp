/// @file
/// @brief The walkway a playground is laid along: slabs to walk on, pits between them, the rock under both.
/// @details Internal. Heights are metres up from the walkway's height 0; what is written into the playground
/// is in the level's metres, y down. A zone lays its slabs from left to right:
/// @code
///   Course course(made, her, options, Zone::Canyons, x);
///   course.begin();
///   course.walk(course.runway());                    // the slab she runs up on
///   const Edge from = course.edge();                 // its end is the edge
///   course.pit(gap, from.h - course.climb());        // rock to fall on, then the far side
///   course.begin();                                  // the next slab
///   course.test("65 % of JD", Measure::JD, .65, from, {course.x, course.h}, course.landing());
/// @endcode
#pragma once
#include "prkos/procgen/playground/playground.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace prkos::playground {

/// A slab's thickness, metres: Platform's own.
inline constexpr double slabM = .4;
/// How far under a slab's top the rock's line is drawn, so that its uneven surface ends within the slab.
inline constexpr double bedM = .4;
/// A face of the rock under a slab's end runs from here behind the end, at its top, to there, at its foot: it
/// strays, and nothing of it may come out into a gap. Between the two lies the least distance the rock's line
/// tells two points apart by; closer ones would make a slope of the face.
inline constexpr double bankTopM = .4, bankFootM = .1, leastM = .3;
/// The rock's surface strays from its line by no more than this, metres.
inline constexpr double strayM = .7;
/// A column needs a slab this wide over it and this much height under it; metres, tried out.
inline constexpr double columnWideM = 1.4, columnHighM = .9;
/// The highest passage the rock's caves can have, metres (the terrain's `clearance`).
inline constexpr double highestPassageM = 9.1;
/// A slab's end inside a room reaches this much further than drawn: the cast joins it to the room's mass.
inline constexpr double indoorEndM = slabM / 2;

struct Edge {
    double x = 0, h = 0;
};

/// @brief Repeatable numbers of one zone: the same whatever other zones a playground has.
class Dice {
public:
    Dice(std::uint32_t seed, Zone zone);
    /// @return A number in [low, high).
    double between(double low, double high);

private:
    std::uint64_t state_;
};

class Course {
public:
    Course(Playground& made, const profile::MovementProfile& her, const Options& options, Zone zone,
           double x);

    // ---- her measures, metres
    double of(profile::Measure measure) const {
        return her.at(measure);
    }
    double height() const {
        return of(profile::Measure::H);
    }
    double width() const {
        return of(profile::Measure::W);
    }
    /// What she needs before an edge to leave it at full speed, and behind one to stop.
    double runway() const;
    double landing() const;
    /// A landing to run up from again.
    double stopAndGo() const {
        return landing() + runway();
    }
    /// The rise of her best jump, and the depth of a pit she gets out of with a quarter of it to spare.
    double bestRise() const;
    double climb() const;

    // ---- the walkway
    /// Start a slab here, at the height the walkway has or another one.
    void begin(std::optional<double> h = std::nullopt);
    /// Go on along, `rise` higher at the end. Over rock, or over nothing (`spanned`).
    void walk(double length, double rise = 0, bool spanned = false);
    /// End the slab: its end is an edge.
    /// @param indoors It ends in a room and is carried there too.
    Edge edge(bool indoors = false);
    /// A pit from the last edge on, its floor at `floorH`, and the walkway's x behind it.
    void pit(double width, double floorH);
    /// Only the near side of one, from the last edge, and only the far side, at an x. `begin` goes on there.
    void pitFrom(double floorH);
    void pitTo(double farX, double floorH);
    /// A slab on its own over the ground at `groundH`; the walkway's x goes behind it.
    void island(double width, double h, double groundH);
    /// The same at a place given. Where a column under it has no room, it lies on a pillar.
    void stand(double left, double right, double h, double groundH);
    void gap(double width) {
        x += width;
    }
    /// The rock's line goes through here, in place of points nearer than it can tell apart.
    void rock(double atX, double h);
    /// The same where the line has room for it; otherwise it stays as it is.
    void rockOn(double atX, double h);

    void test(std::string name, profile::Measure measure, double ratio, Edge from, Edge to, double landingM);
    void note(const std::string& what);
    /// The zone reaches up to this height too.
    void reachUp(double height) {
        top = std::max(top, height);
    }
    Area area() const;

    Id id(const char* what);
    buildings::Platform& platform(std::vector<WorldPoint> line, bool indoors = false);
    /// A room from its outer faces and its roof down to its floor (inside).
    buildings::Room& room(double left, double right, double roofH, double floorH);
    /// Opening a side wall of a room at a height over its floor.
    void entrance(const buildings::Room& room, buildings::Wall wall, double overFloor, double tall);
    /// Windows in a room's rear wall, when visuals are wanted; `clearM` over its floor kept free.
    void windows(buildings::Room& room, double clearM);

    static WorldPoint at(double x, double h) {
        return {x, -h};
    }

    Playground& made;
    const profile::MovementProfile& her;
    const Options& options;
    Zone zone;
    Dice dice;
    double x, h = 0; ///< Where the walkway is.

private:
    double start, top = 0, bottom = 0;
    double lastH = 0;             ///< The height the last slab ended at.
    std::vector<WorldPoint> slab; ///< The slab being laid.
};

} // namespace prkos::playground
