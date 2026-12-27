#include "play/flight.hpp"

#include <array>

namespace seedAndSprocket::play {
namespace {
const std::array<Slider<FlightTuning>, 8> sliderTable = {{
    slider(&FlightTuning::squashSeconds, "squashSeconds", "Pressed by the bat", 0, 150, 5, .001, "ms"),
    slider(&FlightTuning::speed, "speed", "Speed off the bat", .5, 5, .1, 1, "× run"),
    slider(&FlightTuning::keeps, "keeps", "Speed kept in a bounce", 50, 100, 1, .01, "%"),
    wholeSlider(&FlightTuning::bounces, "bounces", "Bounces", 0, 20, ""),
    slider(&FlightTuning::mostSeconds, "mostSeconds", "Longest flight", 1, 20, .5, 1, "s"),
    slider(&FlightTuning::again, "again", "Faster at each hit in flight", 1, 2, .01, 1, "×"),
    slider(&FlightTuning::mostSpeed, "mostSpeed", "Fastest by that", .5, 6, .1, 1, "× run"),
    slider(&FlightTuning::onward, "onward", "Speed kept when it hits another", 10, 100, 1, .01, "%"),
}};
const std::array<Toggle<FlightTuning>, 3> toggleTable = {{
    {&FlightTuning::formerSpeed, "formerSpeed", "As fast as before (45 m/s)"},
    {&FlightTuning::meets, "meets", "Launches the enemies it hits"},
    {&FlightTuning::byMomentum, "byMomentum", "Two that meet part like billiard balls"},
}};
} // namespace

std::span<const Slider<FlightTuning>> flightSliders() {
    return sliderTable;
}
std::span<const Toggle<FlightTuning>> flightToggles() {
    return toggleTable;
}
} // namespace seedAndSprocket::play
