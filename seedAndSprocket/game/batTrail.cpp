#include "game/batTrail.hpp"

#include "prkos/platform/sdl.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace seedAndSprocket {
namespace {
using prkos::math::Vec3;

/// Pieces of curve between two frames: the bat turns up to 40 degrees in one.
constexpr int pieces = 8;
/// Across the ribbon, from the barrel's inner end (0) to past its tip: where, and how bright.
struct Band {
    double across;
    SDL_FColor colour;
};
constexpr std::array<Band, 5> bands{{{-.15, {.1f, .35f, 1, 0}},
                                     {.45, {.15f, .55f, 1, .3f}},
                                     {.88, {.55f, .9f, 1, .8f}},
                                     {1, {1, 1, 1, 1}},
                                     {1.12, {.3f, .75f, 1, 0}}}};

/// Through b and c (Catmull-Rom), at `t` from 0 to 1 between them.
Vec3 curve(const Vec3& a, const Vec3& b, const Vec3& c, const Vec3& d, double t) {
    return (b * 2 + (c - a) * t + (a * 2 - b * 5 + c * 4 - d) * (t * t) +
            (b * 3 - a - c * 3 + d) * (t * t * t)) *
           .5;
}
} // namespace

void BatTrail::follow(const play::Batter& batter, const prkos::biped::SwingTuning& swing, double seconds) {
    const auto& state = batter.animator().swingState();
    if (batter.frame && state.phase == prkos::biped::SwingPhase::Strike) {
        if (strike_ != batter.clock.number()) {
            strike_ = batter.clock.number();
            places_.clear(); // no ribbon from one swing to the next
            since_ = seconds;
        }
        if (const auto bat = prkos::biped::swingBat(batter.rig(), swing, batter.drawnPose());
            bat && (places_.empty() || seconds > places_.back().seconds)) {
            const Vec3 depth{0, 0, batter.depth.drawn(batter.blend.alpha) * play::unitsPerMetre};
            places_.push_back({seconds, bat->hit0 + depth, bat->tip + depth});
        }
    }
    while (!places_.empty() &&
           (seconds - places_.front().seconds > glowSeconds || seconds < places_.front().seconds)) {
        places_.pop_front();
    }
}

bool BatTrail::shine(prkos::aether::EffectSystem& effects, prkos::WorldPoint originM, double rise,
                     double seconds) {
    if (places_.empty()) {
        if (light_) {
            effects.kill(light_);
            effects.release(light_);
            light_ = {};
        }
        return false;
    }
    const Place& last = places_.back();
    const Vec3 tip = last.tip * (1 / play::unitsPerMetre);
    const prkos::aether::Transform at{.position = {originM.x + tip.x, originM.y + tip.y - rise * tip.z}};
    bool made = false;
    if (!light_) {
        light_ = effects.create("swing-light", at, 1);
        effects.start(light_);
        made = bool(light_);
    }
    effects.setTransform(light_, at);
    // it comes up with the strike and goes with the ribbon
    constexpr double riseSeconds = .06;
    const double up = std::clamp((seconds - since_) / riseSeconds, 0., 1.);
    const double left = std::clamp(1 - (seconds - last.seconds) / glowSeconds, 0., 1.);
    effects.setParameter(light_, "glow", up * left * left);
    return made;
}

void BatTrail::draw(SDL_Renderer* renderer, const prkos::Camera& camera, const prkos::Viewport& viewport,
                    prkos::WorldPoint originM, double rise, double seconds) const {
    if (places_.size() < 2) {
        return;
    }
    std::vector<SDL_Vertex> vertices;
    std::vector<int> triangles;
    const auto row = [&](const Vec3& inner, const Vec3& tip, double at) {
        const double left = std::clamp(1 - (seconds - at) / glowSeconds, 0., 1.);
        const float glow = float(left * left);
        for (const Band& band : bands) {
            const Vec3 p = (inner + (tip - inner) * band.across) * (1 / play::unitsPerMetre);
            const auto pixel = camera.project({originM.x + p.x, originM.y + p.y - rise * p.z}, viewport);
            SDL_FColor colour = band.colour;
            colour.a *= glow;
            vertices.push_back({{float(pixel.x), float(pixel.y)}, colour, {}});
        }
        constexpr int wide = int(bands.size());
        if (const int here = int(vertices.size()) - wide; here > 0) {
            for (int k = 0; k + 1 < wide; ++k) {
                const int a = here - wide + k, b = here + k;
                triangles.insert(triangles.end(), {a, a + 1, b, b, a + 1, b + 1});
            }
        }
    };
    const std::size_t last = places_.size() - 1;
    for (std::size_t i = 0; i < last; ++i) {
        const Place &a = places_[i > 0 ? i - 1 : 0], &b = places_[i], &c = places_[i + 1],
                    &d = places_[std::min(i + 2, last)];
        for (int k = i > 0 ? 1 : 0; k <= pieces; ++k) {
            const double t = double(k) / pieces;
            row(curve(a.inner, b.inner, c.inner, d.inner, t), curve(a.tip, b.tip, c.tip, d.tip, t),
                b.seconds + (c.seconds - b.seconds) * t);
        }
    }
    prkos::platform::checkSdl(SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_ADD), "Blend the trail");
    prkos::platform::checkSdl(SDL_RenderGeometry(renderer, nullptr, vertices.data(), int(vertices.size()),
                                                 triangles.data(), int(triangles.size())),
                              "Draw the bat's trail");
    prkos::platform::checkSdl(SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE), "End the trail");
}
} // namespace seedAndSprocket
