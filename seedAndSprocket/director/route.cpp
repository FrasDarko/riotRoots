#include "director/route.hpp"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace seedAndSprocket::director {
std::optional<Route> Route::named(std::string_view name, const Framing& start) {
    Route route;
    route.from = start;
    const double rest = 1;
    if (name == "still") {
        route.legs = {{.seconds = 6}};
    } else if (name == "pan10") {
        route.legs = {{.seconds = rest}, {.seconds = 8, .dx = 80}, {.seconds = rest}};
    } else if (name == "pan20") {
        route.legs = {{.seconds = rest}, {.seconds = 4, .dx = 80}, {.seconds = rest}};
    } else if (name == "turn20") {
        route.legs = {
            {.seconds = rest}, {.seconds = 2, .dx = 40}, {.seconds = 2, .dx = -40}, {.seconds = rest}};
    } else if (name == "fall44") {
        route.legs = {{.seconds = rest}, {.seconds = 1.75, .dy = 77}, {.seconds = 2}};
    } else if (name == "zoom") {
        route.legs = {{.seconds = rest},
                      {.seconds = 1.5, .widthM = 200},
                      {.seconds = 1.5, .widthM = start.widthM},
                      {.seconds = rest}};
    } else if (name == "overview") { // the widest example level from edge to edge, and back to where it began
        route.legs = {{.seconds = rest},
                      {.seconds = 2, .widthM = 420},
                      {.seconds = rest},
                      {.seconds = 2, .widthM = start.widthM},
                      {.seconds = rest}};
    } else if (name == "switch") {
        route.legs = {{.seconds = 9}};
        route.moments = {3, 5, 7, 7.3};
    } else {
        return std::nullopt;
    }
    return route;
}

Framing Route::at(double seconds) const {
    Framing view = from;
    for (const Leg& leg : legs) {
        const double share = std::clamp(seconds / leg.seconds, 0., 1.);
        view.centre.x += leg.dx * share;
        view.centre.y += leg.dy * share;
        if (leg.widthM > 0) { // evenly in how much larger things get
            view.widthM *= std::pow(leg.widthM / view.widthM, share);
        }
        seconds -= leg.seconds;
        if (seconds <= 0) {
            break;
        }
    }
    return view;
}

double Route::seconds() const {
    return std::accumulate(legs.begin(), legs.end(), 0.,
                           [](double sum, const Leg& leg) { return sum + leg.seconds; });
}
} // namespace seedAndSprocket::director
