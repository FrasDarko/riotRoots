#include "prkos/runtime/levelLamps.hpp"

#include <cmath>
#include <numbers>

namespace prkos::paint {
namespace {
/// The number of a lamp among the sources of light: placed lamps have the range that begins with 1; carried
/// lamps and effects have others.
std::uint64_t numberOf(const Id& id) {
    std::uint64_t number = 0;
    for (const auto letter : id) {
        number = number * 131 + std::uint64_t(letter);
    }
    return (number & 0x0fffffffffffffffull) | 0x1000000000000000ull;
}
/// Where a cone shines: x right, y down, z towards the viewer; of length one.
std::array<float, 3> directionOf(const LampCone& cone) {
    constexpr double degree = std::numbers::pi / 180;
    const double heading = cone.headingDeg * degree, into = cone.intoDepthDeg * degree;
    return {float(std::cos(heading) * std::cos(into)), float(std::sin(heading) * std::cos(into)),
            float(-std::sin(into))};
}
} // namespace

std::vector<Lamp> levelLamps(std::span<const LevelLamp> lamps, const Perspective& view) {
    std::vector<Lamp> made;
    made.reserve(lamps.size());
    for (const LevelLamp& lamp : lamps) {
        Lamp& out =
            made.emplace_back(Lamp{.position = {lamp.position.x, view.drawnY(lamp.position.y, lamp.depthM)},
                                   .depthM = lamp.depthM,
                                   .reachM = float(lamp.reachM),
                                   .strength = float(lamp.strength),
                                   .colour = lamp.colour,
                                   .id = numberOf(lamp.id),
                                   .radiusM = lamp.radiusM,
                                   .stripLengthM = lamp.stripLengthM,
                                   .fogShare = float(lamp.fogShare),
                                   .seen = true});
        if (lamp.cone) {
            out.apertureRad = float(lamp.cone->openingDeg * std::numbers::pi / 180);
            out.direction = directionOf(*lamp.cone);
            out.hoodM = float(lamp.cone->hoodM);
        }
    }
    return made;
}

std::vector<Lamp> fixtureLamps(std::span<const lightFixtures::Lamp> lamps, const Perspective& view,
                               std::span<const lightFixtures::CastLamp> cast) {
    auto lights = levelLamps(fixtureLights(lamps, view, cast), view);
    for (Lamp& lamp : lights) {
        lamp.seen = false;
        lamp.bodyM = 4.2 * lamp.radiusM;
    }
    return lights;
}

std::shared_ptr<const std::vector<FixtureLook>> fixtureLooks(std::span<const lightFixtures::Lamp> lamps) {
    if (lamps.empty()) {
        return nullptr;
    }
    std::vector<FixtureLook> looks;
    looks.reserve(lamps.size());
    for (const auto& lamp : lamps) {
        looks.push_back({.metal = lightFixtures::linear(lamp.metal.colour),
                         .metalRoughness = float(lamp.metal.roughness),
                         .glass = lightFixtures::linear(lamp.glass.colour),
                         .glassRoughness = float(lamp.glass.roughness),
                         .light = lightFixtures::linear(lamp.light.colour),
                         .fresnel = float(lamp.glass.fresnel),
                         .metallic = float(lamp.metal.metallic),
                         .burning = float(lamp.light.burning())});
    }
    return std::make_shared<const std::vector<FixtureLook>>(std::move(looks));
}
} // namespace prkos::paint
