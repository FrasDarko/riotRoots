#include "play/division.hpp"

#include <array>

namespace seedAndSprocket::play {
namespace {
const std::array<Slider<DivisionTuning>, 4> sliderTable = {{
    slider(&DivisionTuning::meanSeconds, "meanSeconds", "One divides every (0: never)", 0, 120, 1, 1, "s"),
    wholeSlider(&DivisionTuning::mostInRoom, "mostInRoom", "Most in a room", 1, 40, ""),
    slider(&DivisionTuning::speed, "speed", "The two part at", .5, 15, .5, unitsPerMetre, "m/s"),
    slider(&DivisionTuning::apart, "apart", "And stop so far apart", .5, 10, .5, unitsPerMetre, "m"),
}};
} // namespace

std::span<const Slider<DivisionTuning>> divisionSliders() {
    return sliderTable;
}
} // namespace seedAndSprocket::play
