/// @file
/// @brief Measured trips of the camera through a level: the same way every time, at the speed play reaches.
/// @details A route is followed in simulated time while the game runs as it does in play: nothing waits for
/// the rock to be painted, which is what it is there to show (`--route`, RunReport). It starts at the view
/// `--focus` gives and stands still at both ends, so that the report also has what comes before and after.
///
/// One of them leads no camera but plays: the characters are switched at given moments and the camera follows
/// them as it does for a player.
///
/// @code
///   const auto route = seedAndSprocket::Route::named("fall44", {{290, -45}, 8});
///   camera.place(route->at(seconds).centre, route->at(seconds).widthM);   // every simulation step
///   bool over = seconds >= route->seconds();
/// @endcode
#pragma once
#include "prkos/geometry/camera.hpp"

#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace seedAndSprocket {
/// @brief What a camera shows: a point of the level, metres, and how many metres across.
struct RouteView {
    prkos::WorldPoint centre{};
    double widthM = 8;
};
/// @brief A way of the camera in time.
class Route {
public:
    /// The names `named` knows, for the usage text.
    static constexpr std::string_view names = "still, pan10, pan20, turn20, fall44, zoom, overview, switch";
    /// @param name still: 6 s without a move; pan10, pan20: 80 m to the right at 10 or 20 m/s; turn20: 40 m
    /// there and back at 20 m/s; fall44: 77 m down at 44 m/s, the fastest a character falls; zoom: from the
    /// width it starts at to 200 m and back, 1.5 s each way; switch: 9 s of play, in which the next character
    /// is taken after 3, 5, 7 and, at once back again, 7.3 s.
    /// @return None for a name it does not know.
    static std::optional<Route> named(std::string_view name, const RouteView& start);
    /// @return What the camera shows after `seconds`; the end's view after the end.
    RouteView at(double seconds) const;
    /// @return How long it takes.
    double seconds() const;
    /// @return When the next character is taken, seconds; none for a route that leads the camera.
    std::span<const double> switches() const {
        return moments;
    }
    /// @return Whether it leads the camera, instead of letting it follow the characters.
    bool leads() const {
        return moments.empty();
    }

private:
    /// A straight part of the way: so long, so far, to this width (0: as before), at an even speed.
    struct Leg {
        double seconds{}, dx{}, dy{}, widthM{};
    };
    RouteView from;
    std::vector<Leg> legs;
    std::vector<double> moments; ///< switches().
};
} // namespace seedAndSprocket
