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
constexpr std::size_t shadowSetting = 0, rockSetting = 1;
} // namespace

Quality::Quality(const Options& options)
    : governs(options.features.quality && (options.frames == 0 || options.targetFps)),
      governor({.targetMs = 1000 / options.targetFps.value_or(60)},
               {{.name = "shadows",
                 .answers = prkos::sokrat::Strain::Shadows,
                 .best = stepOf(options.shadowDetail),
                 .least = std::max(stepOf(options.shadowDetail), stepOf(options.leastShadowDetail))},
                {.name = "rock",
                 .answers = prkos::sokrat::Strain::Picture,
                 .best = stepOf(options.detail),
                 .least = std::max(stepOf(options.detail), stepOf(options.leastDetail))}}) {}

bool Quality::follow(const prkos::sokrat::QualityFrame& frame) {
    if (!governs) {
        return false;
    }
    const QualityDecision* decision = governor.follow(frame);
    if (const auto* known = governor.outcome()) {
        SDL_Log("Quality, %s %s: 95 of 100 frames within %.1f ms, %.1f before",
                governor.settings()[known->setting].name.c_str(),
                prkos::paint::detailName(detailOf(known->to)), known->afterMs, known->beforeMs);
    }
    if (!decision) {
        return false;
    }

#ifdef PRKOS_ATLAS
    latest = *decision;
#endif
    SDL_Log("Quality, %s %s -> %s after %.1f s (%s): 95 of 100 frames within %.1f ms, expected %s%.1f",
            governor.settings()[decision->setting].name.c_str(),
            prkos::paint::detailName(detailOf(decision->from)),
            prkos::paint::detailName(detailOf(decision->to)), decision->atSeconds,
            prkos::sokrat::reasonName(decision->reason), decision->beforeMs,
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
std::string Quality::lowered() const {
    std::string text;
    for (std::size_t i = 0; i < governor.settings().size(); ++i) {
        if (governor.value(i) > governor.settings()[i].best) {
            text += "  " + governor.settings()[i].name + " " +
                    prkos::paint::detailName(detailOf(governor.value(i)));
        }
    }
    return text;
}
} // namespace seedAndSprocket
