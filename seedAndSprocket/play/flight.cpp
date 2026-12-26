#include "play/flight.hpp"

#include <array>

namespace seedAndSprocket::play {
namespace {
const std::array<Slider<FlightTuning>, 1> sliderTable = {{
    slider(&FlightTuning::speed, "speed", "Speed off the bat", .5, 5, .1, 1, "× run"),
}};
const std::array<Toggle<FlightTuning>, 1> toggleTable = {{
    {&FlightTuning::formerSpeed, "formerSpeed", "As fast as before (45 m/s)"},
}};
} // namespace

std::span<const Slider<FlightTuning>> flightSliders() {
    return sliderTable;
}
std::span<const Toggle<FlightTuning>> flightToggles() {
    return toggleTable;
}
} // namespace seedAndSprocket::play
