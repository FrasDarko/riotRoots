/// @file
/// @brief The way of the bat in a strike, in the world: where the arm and the bat point at each moment
/// before and after the contact.
/// @details An arc is a table of angles in the plane of play: 0 the way she strikes, 90 up, in degrees. They
/// are plain numbers and may go on past a whole turn: in between they are interpolated as numbers, through
/// every key, and only then made directions. Neither her turn over nor her pose has a part in it, which is
/// what makes a strike work upside down. Time zero is the contact; the table's times are fixed, the values
/// are a designer's.
///
/// @code
///   layers::BatArcs arcs;                                             // the built-in ones
///   layers::ArcAngles now = layers::arcAt(arcs[layers::Aim::Flat], -.02);   // 20 ms before the contact
///   const math::Vec2 way = layers::directionOf(now.bat, side);        // side: +1 right, -1 left
/// @endcode
#pragma once
#include "prkos/math/vector.hpp"

#include <array>
#include <cstddef>
#include <string_view>

namespace prkos::layers {

enum class Aim { Flat, Down, Up };
inline constexpr std::size_t aimCount = 3;
/// @return The aim's name for files and tests ("flat").
std::string_view nameOf(Aim aim);
/// @return What a tool calls it ("Straight ahead").
std::string_view labelOf(Aim aim);

struct ArcAngles {
    double upperArm = 0, forearm = 0, bat = 0;
    bool operator==(const ArcAngles&) const = default;
};
struct BatKey {
    double ms = 0; ///< Before (-) or after the contact.
    ArcAngles angles;
    bool operator==(const BatKey&) const = default;
};
/// @brief Two keys before the contact, the contact, two after it.
using BatArc = std::array<BatKey, 5>;
inline constexpr std::size_t contactKey = 2;

class BatArcs {
public:
    BatArcs();
    BatArc& operator[](Aim aim) {
        return arcs_[static_cast<std::size_t>(aim)];
    }
    const BatArc& operator[](Aim aim) const {
        return arcs_[static_cast<std::size_t>(aim)];
    }
    bool operator==(const BatArcs&) const = default;

private:
    std::array<BatArc, aimCount> arcs_;
};

/// @return The angles at a time from the contact, seconds; past its ends the arc is held.
ArcAngles arcAt(const BatArc& arc, double seconds);

/// @param side +1 she strikes to the right, -1 to the left: the angles are mirrored.
/// @return The angle's direction in the level: x right, y down.
math::Vec2 directionOf(double deg, int side);

} // namespace prkos::layers
