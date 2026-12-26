#include "prkos/motion/layers/animation.hpp"

namespace prkos::layers {
std::string_view sectionLabel(std::string_view section) {
    return section == "shapes"   ? "Shapes off her feet"
           : section == "air"    ? "In the air"
           : section == "spin"   ? "Turning over"
           : section == "facing" ? "Facing"
                                 : "Changes of shape";
}

std::vector<Number> numbersOf(Animation& a) {
    std::vector<Number> out;
    for (std::size_t i = 0; i < shapeCount; ++i) {
        const ShapeName name = static_cast<ShapeName>(i);
        for (const ShapePart& part : shapeParts()) {
            out.push_back({&(a.shapes[name].*part.member), "shapes", nameOf(name), labelOf(name), part.key,
                           part.label, "\u00b0", -360, 360, 1});
        }
    }
    const auto share = [&](std::string_view section, double& value, std::string_view key,
                           std::string_view label, double least, double most) {
        out.push_back({&value, section, {}, {}, key, label, "", least, most, .01});
    };
    share("air", a.air.riseAbove, "riseAbove", "Goes up above", 0, 1);
    share("air", a.air.reachBelow, "reachBelow", "Comes down below", -1, 0);
    share("air", a.air.drift, "drift", "Drifts to the next shape", 0, 1);
    const auto time = [&](std::string_view section, double& value, std::string_view key,
                          std::string_view label) {
        out.push_back({&value, section, {}, {}, key, label, "ms", 0, 400, 5, 1000});
    };
    time("air", a.air.pushOffSeconds, "pushOffSeconds", "Pushing off a wall lasts");
    const auto angle = [&](std::string_view section, double& value, std::string_view key,
                           std::string_view label, std::string_view unit, double most, double step) {
        out.push_back({&value, section, {}, {}, key, label, unit, 0, most, step});
    };
    share("spin", a.spin.runShare, "runShare", "A jump turns her above this share of the run", 0, 1);
    share("spin", a.spin.inFlight, "inFlight", "Share of the flight a turn takes", .3, 1);
    angle("spin", a.spin.fastestDegPerSecond, "fastest", "Fastest", "\u00b0/s", 1080, 10);
    out.push_back({&a.spin.followPerSecond, "spin", {}, {}, "follow", "Follows", "/s", 1, 60, 1});
    time("spin", a.spin.tuckBelowSeconds, "tuckBelowSeconds", "Only tucks with less flight left than");
    angle("spin", a.spin.shapeUntilDeg, "shapeUntil", "Holds its shape until", "\u00b0 left", 180, 1);
    angle("spin", a.spin.rollAboveDeg, "rollAbove", "Rolls out a landing with over", "\u00b0 left", 180, 1);
    angle("facing", a.facing.fastestDegPerSecond, "fastest", "Fastest", "\u00b0/s", 2400, 50);
    TransitionTimes& t = a.transitions;
    time("transitions", t.landing, "landing", "Landing");
    time("transitions", t.roll, "roll", "Roll");
    time("transitions", t.pushOff, "pushOff", "Off a wall");
    time("transitions", t.tuck, "tuck", "Salto");
    time("transitions", t.rise, "rise", "Going up");
    time("transitions", t.run, "run", "Run");
    time("transitions", t.cartwheel, "cartwheel", "Cartwheel");
    time("transitions", t.wall, "wall", "Wall");
    time("transitions", t.idle, "idle", "Standing");
    time("transitions", t.fall, "fall", "Top and way down");
    return out;
}
} // namespace prkos::layers
