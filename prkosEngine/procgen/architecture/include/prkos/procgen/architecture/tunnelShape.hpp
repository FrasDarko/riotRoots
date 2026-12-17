#pragma once
/// @file
/// @brief A tunnel's own geometry, in metres with +Y down: its walking line, a ceiling over it that is
/// shaped independently, and the flares with which it opens towards the rooms it joins.
/// @details A tunnel is not a room bent to fit: its floor follows the path it was dug along, eased
/// where the slope changes so it is walked without a knock, and its ceiling is drawn over that floor
/// by its own profile — following it, level, arched or in straight segments — never closer to it than
/// the clearance. Towards each mouth the ceiling rises by a flare over a transition length, so the
/// passage widens where it meets a room or the open air.
/// @code
///   using namespace prkos::architecture;
///   TunnelDesign design;                 // a curved floor, the ceiling following it 2.35 m up
///   design.ceilingProfile = "arched";
///   const auto lines = tunnelLines({{0, 0}, {6, 0}, {12, -3}}, design, .3);
///   // lines.floor: the walking line; lines.ceiling: the ceiling's underside; lines.roof: the top of
///   // its slab, .3 m higher
/// @endcode
#include "prkos/procgen/structure/organic.hpp"
#include <span>
#include <string>
#include <string_view>

namespace prkos::architecture {
/// @brief How a tunnel's floor and ceiling are shaped. Lengths in metres.
struct TunnelDesign {
    std::string floorProfile = "curved";   ///< How changes of slope are eased: curved, straight or segmented.
    std::string ceilingProfile = "follow"; ///< follow, level, arched or segmented.
    double clearanceM = 2.35;              ///< The least clear height over the walking line.
    double ceilingRiseM = .6;   ///< The crown of an arched ceiling, or the extra height of a level one.
    double entranceFlareM = .5; ///< How much higher the ceiling stands at the left mouth.
    double exitFlareM = .5;     ///< How much higher it stands at the right mouth.
    double transitionM = 2.;    ///< Over how long a flare eases into the clearance.
    bool autoJunction = true; ///< Meet a room with one shared portal frame, its own frames kept clear of it.
    bool operator==(const TunnelDesign&) const = default;
};
/// @return The names of the floor profiles, the default first.
std::span<const std::string_view> tunnelFloorProfiles();
/// @return The names of the ceiling profiles, the default first.
std::span<const std::string_view> tunnelCeilingProfiles();
/// @brief A tunnel's lines, each running left to right over the same span.
struct TunnelLines {
    organic::Ring floor;   ///< The walking line.
    organic::Ring ceiling; ///< The underside of the ceiling.
    organic::Ring roof;    ///< The top of the ceiling's slab.
    bool operator==(const TunnelLines&) const = default;
};
/// @param path The line the tunnel was dug along, left to right; its corners are eased by the floor
/// profile.
/// @param slabM The depth of the ceiling's slab.
/// @return The lines at stations at most 0.25 m apart; none for a path of fewer than two points.
TunnelLines tunnelLines(const organic::Ring& path, const TunnelDesign& design, double slabM);
} // namespace prkos::architecture
