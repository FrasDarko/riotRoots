/// @file
/// @brief A lamp as its designer decided it: which walls hold it, how many balloons it has and who holds
/// which, its seed and shape, what it is made of and how it burns. Everything else is derived
/// (prkos/procgen/lightFixtures/casting.hpp).
/// @details Mounts, balloons and contacts have identifiers, unique in their lamp: what refers to one never
/// means another because something before it was removed.
///
/// @code
///   using namespace prkos::lightFixtures;
///   Lamp lamp{.id = u"hall-lamp", .room = u"hall", .seed = 8245};
///   lamp.mounts = {{u"m1", Side::Left, .4}, {u"m2", Side::Ceiling, .6}};
///   lamp.balloons = {{u"b1", {{u"c1"}, {u"c2"}}},             // held by both mounts in turn
///                    {u"b2", {{u"c3", Id(u"m2")}}}};          // by the ceiling, decided by hand
///   lamp.supply = u"m2";
///   bool usable = lamp.valid();
///   std::size_t holds = mountOf(lamp, 0, 1);                  // 1: the ceiling
/// @endcode
#pragma once
#include "prkos/procgen/lightFixtures/plan.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

namespace prkos::lightFixtures {
/// The way lamps are made now. A level keeps the number its lamps were made with, so that a later generator
/// does not change them unasked.
inline constexpr std::uint32_t generatorVersion = 1;

/// @brief The sides of a room a mount can stand on.
enum class Side : std::uint8_t { Left, Right, Ceiling, Floor };
inline constexpr std::size_t sideCount = 4;
/// @brief A place on a wall where branches grow out.
struct Mount {
    Id id;
    Side side = Side::Ceiling;
    /// How far along the side, 0 to 1: down a wall, along a ceiling or a floor to the right.
    double at = .5;
    bool operator==(const Mount&) const = default;
};
/// @brief Where a balloon is held.
struct Contact {
    Id id;
    std::optional<Id> mount{}; ///< Which mount holds it; none: the one whose turn it is (mountOf()).
    WorldPoint moveM{};        ///< Moved in the lamp's plane from where it would lie.
    bool operator==(const Contact&) const = default;
};
struct Balloon {
    Id id;
    std::vector<Contact> contacts; ///< 1 to mostContacts.
    bool operator==(const Balloon&) const = default;
};

using Colour = std::array<std::uint8_t, 3>; ///< sRGB.
/// @return The colour in linear light, each part 0 to 1.
std::array<float, 3> linear(const Colour& colour);
/// @brief What the branches are made of.
struct MetalLook {
    Colour colour{0x9a, 0x80, 0x5d};
    double metallic = .18, roughness = .62;
    bool operator==(const MetalLook&) const = default;
};
/// @brief What the balloons are made of, burning or not.
struct GlassLook {
    Colour colour{0x9b, 0xaf, 0xa6};
    double roughness = .32;
    double fresnel = .13; ///< How bright its edge is, 0 to 1.
    bool operator==(const GlassLook&) const = default;
};
struct LampLight {
    bool on = true;
    double power = .74;              ///< 0 to 1.
    Colour colour{0xff, 0xdb, 0x93}; ///< Of the light and of the glass that gives it.
    double strength = 1;             ///< Of the light it throws into the room, 0 to 4.
    /// @return How strongly it burns, 0 to 1.
    double burning() const {
        return on ? power : 0;
    }
    bool operator==(const LampLight&) const = default;
};
struct Lamp {
    Id id;
    Id room; ///< The room it hangs in; it moves with it.
    std::uint32_t generator = generatorVersion;
    std::uint32_t seed{};
    double glassM = .5; ///< About how long one balloon is; the whole lamp's measures follow from it.
    /// How far in front of the rear wall its middle lies. Kept within what lies behind the characters.
    double beforeWallM = 1;
    std::vector<Mount> mounts{};     ///< 1 to mostMounts.
    std::vector<Balloon> balloons{}; ///< 1 to mostBalloons.
    Shape shape{};
    MetalLook metal{};
    GlassLook glass{};
    LampLight light{};
    Id supply{}; ///< The mount behind which its power would come in; stays when mounts change their order.
    /// @return Whether everything lies inside its range, identifiers are unique and every one that is named
    /// exists.
    bool valid() const;
    bool operator==(const Lamp&) const = default;
};
/// How large a balloon may be and how far in front of the wall a lamp may hang.
inline constexpr double leastGlassM = .3, mostGlassM = 1.2, leastBeforeWallM = .3, mostBeforeWallM = 3;
inline constexpr double mostMoveM = 2; ///< How far a contact may be moved along x and along y.

/// @return Which mount holds a contact: the one it names, else they take turns, a balloon's first contact
/// going to the next mount after that of the balloon before it.
/// @pre The lamp is valid; the balloon and the contact exist.
std::size_t mountOf(const Lamp& lamp, std::size_t balloon, std::size_t contact);
} // namespace prkos::lightFixtures
