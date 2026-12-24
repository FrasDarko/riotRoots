#include "game/quality.hpp"

#include <SDL3/SDL.h>

#include <algorithm>

namespace seedAndSprocket {
namespace {
using prkos::paint::Detail;
using prkos::sokrat::QualityDecision;

/// The governor counts from the finest up.
int stepOf(Detail detail) {
    return int(Detail::Full) - int(detail);
}
Detail detailOf(int step) {
    return Detail(int(Detail::Full) - step);
}
constexpr std::size_t shadowSetting = 0, rockSetting = 1, smokeSetting = 2, airSetting = 3;
const char* description(std::size_t setting, int step) {
    constexpr std::array steps{"0", "1", "2", "3", "4", "5"};
    if (setting == smokeSetting)
        return step ? "adaptive" : "full";
    return setting == airSetting ? steps.at(std::size_t(step)) : prkos::paint::detailName(detailOf(step));
}
} // namespace

Quality::Quality(const Options& options, bool atmosphere)
    : governs(options.features.quality && (options.frames == 0 || options.targetFps)),
      governor({.targetMs = 1000 / options.targetFps.value_or(60)},
               {{.name = "shadows",
                 .answers = prkos::sokrat::Strain::Shadows,
                 .best = stepOf(options.shadowDetail),
                 .least = std::max(stepOf(options.shadowDetail), stepOf(options.leastShadowDetail))},
                {.name = "rock",
                 .answers = prkos::sokrat::Strain::Picture,
                 .best = stepOf(options.detail),
                 .least = std::max(stepOf(options.detail), stepOf(options.leastDetail))},
                // Trying a cheaper plume must not lock out resolution changes if there was no smoke.
                {.name = "smoke",
                 .answers = prkos::sokrat::Strain::Picture,
                 .best = 0,
                 .least = options.aether && atmosphere ? 1 : 0},
                // Leave the ambient-only step to explicit previews. In play, lower the
                // transfer resolution under load while keeping every lamp in the fog.
                {.name = "aether",
                 .answers = prkos::sokrat::Strain::Picture,
                 .best = 1,
                 .least = options.aether && atmosphere ? prkos::aether::lastTransferStep : 1}}) {}

bool Quality::follow(const prkos::sokrat::QualityFrame& frame) {
    if (!governs) {
        return false;
    }
    auto sample = frame;
    // Once surface shadows reach their floor the remaining load belongs to the picture.
    sample.shadowsCast &= governor.value(shadowSetting) < governor.settings()[shadowSetting].least;
    const QualityDecision* decision = governor.follow(sample);
    if (const auto* known = governor.outcome()) {
        SDL_Log("Quality, %s %s: 95 of 100 frames within %.1f ms, %.1f before",
                governor.settings()[known->setting].name.c_str(), description(known->setting, known->to),
                known->afterMs, known->beforeMs);
    }
    if (!decision) {
        return false;
    }

#ifdef PRKOS_ATLAS
    latest = *decision;
#endif
    SDL_Log("Quality, %s %s -> %s after %.1f s (%s): 95 of 100 frames within %.1f ms, expected %s%.1f",
            governor.settings()[decision->setting].name.c_str(),
            description(decision->setting, decision->from), description(decision->setting, decision->to),
            decision->atSeconds, prkos::sokrat::reasonName(decision->reason), decision->beforeMs,
            decision->expectedMs > 0 ? "" : "less than ",
            decision->expectedMs > 0 ? decision->expectedMs : decision->beforeMs);
    return true;
}

Detail Quality::rock() const {
    return detailOf(governor.value(rockSetting));
}
Detail Quality::shadows() const {
    return detailOf(governor.value(shadowSetting));
}
int Quality::aetherStep() const {
    const int step = governor.value(airSetting);
    return step > 1 ? step : governor.value(smokeSetting);
}
std::string Quality::lowered() const {
    std::string text;
    for (std::size_t i = 0; i < governor.settings().size(); ++i) {
        if (governor.value(i) > governor.settings()[i].best) {
            text += "  " + governor.settings()[i].name + " " + description(i, governor.value(i));
        }
    }
    return text;
}
} // namespace seedAndSprocket
