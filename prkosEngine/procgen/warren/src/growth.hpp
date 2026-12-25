/// @file
/// @brief Internal: a house while it grows, and the measures and the dice its parts share.
#pragma once
#include "prkos/procgen/warren/warren.hpp"

#include <cmath>
#include <optional>
#include <utility>

namespace prkos::warren {

/// Coordinates are drawn on this grid, metres, so that walls meant to be shared are.
inline constexpr double gridM = .2;
inline double onGrid(double v) {
    return std::round(v / gridM) * gridM;
}

/// @brief Repeatable random numbers (splitmix64).
class Dice {
public:
    explicit Dice(std::uint64_t seed) : state_(seed * 0x9e3779b97f4a7c15ull + 1) {}
    double between(double low, double high);
    bool chance(double share) {
        return between(0, 1) < share;
    }
    std::size_t below(std::size_t n) {
        return n ? std::size_t(between(0, double(n))) % n : 0;
    }
    int sign() {
        return chance(.5) ? 1 : -1;
    }

private:
    std::uint64_t state_;
};

/// @brief What the layout asks of her, from the profile.
struct Measures {
    explicit Measures(const profile::MovementProfile& profile);
    const profile::MovementProfile& her;
    double height;    ///< Her own.
    double riseM;     ///< The highest step a way through asks for.
    double hatchM;    ///< The same through a hatch, straight up.
    double headM;     ///< The least room kept over a surface she stands on.
    double doorM;     ///< The height of a door.
    double hatchWide; ///< And the width of a hatch, wide enough for the Crawler.
    /// The steepest floor walked on, rise over run: under the 35 degrees at which she starts to slide.
    static constexpr double slope = .56;
    /// How far apart two edges may lie, the second `rise` higher.
    double gap(double rise) const;
    /// How high she has to jump to land `along` metres away and `rise` higher; nothing when she cannot.
    std::optional<double> apex(double along, double rise) const;
};

/// @brief What a room is for: its size, its windows and its platforms follow from it.
enum class Role { Cell, Corridor, Shaft, Chamber, Gallery, Hall };

/// @brief Something that opens over a room's floor, to be reached from it.
struct Port {
    double x = 0;       ///< The edge she lands past; a hatch's middle.
    int way = 1;        ///< On which side of it she lands: 1 right, -1 left.
    double y = 0;       ///< The floor she lands on.
    bool hatch = false; ///< Straight up through the ceiling instead.
};
struct Cell {
    Bounds box{};
    Role role{};
    int steps = 0; ///< From the entrance, along the tree it grew in.
    std::vector<Port> ports;
    std::vector<Bounds> free; ///< Kept clear of platforms: doors, hatches, the ends of ramps.
    std::vector<std::pair<double, double>> holes; ///< Where its floor is open, from and to x.
    std::vector<buildings::Platform> slabs;
};
struct Link {
    JointKind kind{};
    std::size_t a = 0, b = 0; ///< The one on the left or above first.
    double at = 0;            ///< The middle of a hatch.
};
/// What stands already and is kept clear of, with the distance to keep.
struct Obstacle {
    Bounds box{};
    double clearM = 3;
};

inline double wide(const Bounds& b) {
    return b.right - b.left;
}
inline double tall(const Bounds& b) {
    return b.bottom - b.top;
}
/// The distance between two boxes along x and along y; negative where they overlap.
inline double gapX(const Bounds& a, const Bounds& b) {
    return std::max(a.left - b.right, b.left - a.right);
}
inline double gapY(const Bounds& a, const Bounds& b) {
    return std::max(a.top - b.bottom, b.top - a.bottom);
}
/// The boxes a tunnel along a line of floor points takes, structure and all.
std::vector<Bounds> boxesOf(const std::vector<buildings::TunnelPoint>& line, double clearWidthM);

struct GrowthPlan {
    Bounds entrance{};  ///< The first room.
    int inwards = 1;    ///< The side the house lies on from its entrance: 1 right, -1 left.
    bool walled = true; ///< Nothing beyond the entrance's outer wall.
    Bounds limits{};
    int fewest = 20, rooms = 20; ///< It grows to `rooms`, and is good from `fewest` on.
    double climbs = .6;          ///< The share of its joints that lead up.
    bool buried = false;
    bool cellar = false; ///< It keeps a way down through one of its floors, or does not grow at all.
};
/// @brief A ramp through the floor of a room, on down past everything under it.
struct Descent {
    std::size_t room = 0;
    int side = 1;   ///< Which way it goes down: 1 right, -1 left.
    double x = 0;   ///< Where the floor starts to fall.
    Bounds mouth{}; ///< Where it lies open in the room's floor.
};
struct GrownHouse {
    std::vector<Cell> cells;
    std::vector<Link> links;
    std::vector<buildings::Tunnel> ramps; ///< Of links of that kind, `link` in order.
    std::vector<std::size_t> rampLinks;
    std::optional<Descent> descent;
    Bounds bounds{};
    /// How many rooms a way takes from one to each of the others, both counted.
    std::vector<int> distances(std::size_t from) const;
};
/// @return A grown house, or nothing when it stopped growing too early.
std::optional<GrownHouse> grow(const GrowthPlan& plan, const Measures& m,
                               const std::vector<Obstacle>& obstacles, Dice& dice);

/// @brief Lay the platforms of a room: ways up to its ports, then more in a large one.
/// @return False when no way up to one of its ports was found.
bool furnish(Cell& cell, const Measures& m, Dice& dice, std::vector<Hop>& hops);
/// @return Whether ways up to all of a room's ports are readily found: asked while a house grows, so that a
/// joint nobody could use is never made.
bool furnishable(const Cell& cell, const Measures& m, std::uint64_t seed);
/// @brief Windows and lamps, by the room's role and whether it lies under the ground.
void dress(Cell& cell, buildings::Room& room, bool buried, Dice& dice, std::vector<Lamp>& lamps);

} // namespace prkos::warren
