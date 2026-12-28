#include "prkos/level/levelFixtures.hpp"

#include <algorithm>
#include <cmath>

namespace prkos {
namespace {
/// How far the light of glass as large as one balloon of half a metre reaches and how strong it is when it
/// burns fully; both grow with the glass. Several balloons share the lamp's power, so that more of them make
/// a lamp brighter but not as many times.
constexpr double usualRadiusM = .22, usualReachM = 6.5, usualStrength = 2.2;
} // namespace

std::vector<lightFixtures::CastLamp> hangFixtures(const LevelDocument& document,
                                                  std::span<buildings::Building> built,
                                                  std::span<const lightFixtures::CastLamp> previous) {
    auto cast = lightFixtures::castLamps(document.fixtures, built, document.buildingStyle,
                                         document.perspective, previous);
    lightFixtures::hang(cast, built);
    return cast;
}

std::vector<LevelLamp> fixtureLights(const LevelDocument& document,
                                     std::span<const lightFixtures::CastLamp> cast) {
    std::vector<LevelLamp> lights;
    for (std::size_t k = 0; k < cast.size() && k < document.fixtures.size(); ++k) {
        const auto& lamp = document.fixtures[k];
        const double burning = lamp.light.burning() * lamp.light.strength /
                               std::sqrt(double(std::max<std::size_t>(cast[k].glows.size(), 1)));
        if (!(burning > 0)) {
            continue;
        }
        for (const auto& glow : cast[k].glows) {
            const double large = std::clamp(glow.radiusM / usualRadiusM, .5, 3.);
            LevelLamp& light = lights.emplace_back();
            light.id = lamp.id + u"/" + lamp.balloons[glow.balloon].id;
            light.position = glow.at;
            light.colour = lightFixtures::linear(lamp.light.colour);
            light.strength = std::min(10., usualStrength * burning * std::sqrt(large));
            light.reachM = std::min(20., usualReachM * std::sqrt(large));
            light.radiusM = std::clamp(glow.radiusM, .01, 1.);
            light.depthM = glow.depthM - document.perspective.gameplayDepthM();
            light.fogShare = 0; // fog is drawn over the characters, who stand in front of the lamp
        }
    }
    return lights;
}
} // namespace prkos
