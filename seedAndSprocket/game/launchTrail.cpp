#include "game/launchTrail.hpp"

#include "prkos/platform/sdl.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace seedAndSprocket {
namespace {
using prkos::math::Vec2;

/// Across the streak, in shares of its half width: a wide faint glow about a bright core of the orb's gold.
struct Band {
    double across;
    SDL_FColor colour;
};
constexpr std::array<Band, 7> bands{{{-1, {1, .45f, .08f, 0}},
                                     {-.42, {1, .6f, .15f, .3f}},
                                     {-.16, {1, .8f, .35f, .85f}},
                                     {0, {1, .97f, .8f, 1}},
                                     {.16, {1, .8f, .35f, .85f}},
                                     {.42, {1, .6f, .15f, .3f}},
                                     {1, {1, .45f, .08f, 0}}}};
/// Half its width at the enemy, metres, and the share of it left at the far end.
constexpr double halfWidthM = .3, farShare = .25;

/// The unit vector along `v`, zero for none.
Vec2 along(Vec2 v) {
    const double length = std::hypot(v.x, v.y);
    return length > 1e-9 ? v * (1 / length) : Vec2{};
}
} // namespace

void LaunchTrails::follow(const enemies::Enemies& foes, double seconds) {
    using Event = enemies::EnemyEvent::Kind;
    const auto trailOf = [&](std::uint32_t enemy) -> Trail* {
        const auto found = std::ranges::find(trails_.rbegin(), trails_.rend(), enemy, &Trail::enemy);
        return found == trails_.rend() ? nullptr : &*found;
    };
    std::vector<std::uint32_t> turned; // drawn between two steps, it may still lie before the wall it met
    for (const auto& event : foes.events()) {
        if (event.kind == Event::Launched) {
            trails_.push_back({event.enemy, {{seconds, event.position}}});
        } else if (event.kind == Event::Bounced || event.kind == Event::Exploded) {
            if (Trail* trail = trailOf(event.enemy)) {
                trail->places.push_back({seconds, event.position});
                turned.push_back(event.enemy);
            }
        }
    }
    for (const auto& enemy : foes.all()) {
        if (enemy.state == enemies::Enemy::State::Launched &&
            std::ranges::find(turned, enemy.id) == turned.end()) {
            if (Trail* trail = trailOf(enemy.id);
                trail && (trail->places.empty() || seconds > trail->places.back().seconds)) {
                trail->places.push_back({seconds, enemy.drawnPosition});
            }
        }
    }
    for (Trail& trail : trails_) {
        while (!trail.places.empty() && seconds - trail.places.front().seconds > glowSeconds) {
            trail.places.pop_front();
        }
    }
    std::erase_if(trails_, [](const Trail& trail) { return trail.places.empty(); });
}

void LaunchTrails::draw(SDL_Renderer* renderer, const prkos::Camera& camera, const prkos::Viewport& viewport,
                        const arena::LevelArena& level, double seconds) const {
    std::vector<SDL_Vertex> vertices;
    std::vector<int> triangles;
    constexpr int wide = int(bands.size());
    const auto row = [&](const Place& place, Vec2 way) {
        const double left = std::clamp(1 - (seconds - place.seconds) / glowSeconds, 0., 1.);
        const double half = halfWidthM * (farShare + (1 - farShare) * left);
        const auto middle = level.toMetres(place.at);
        for (const Band& band : bands) {
            const double off = half * band.across;
            const auto p = camera.project({middle.x - way.y * off, middle.y + way.x * off}, viewport);
            SDL_FColor colour = band.colour;
            colour.a *= float(left * std::sqrt(left));
            vertices.push_back({{float(p.x), float(p.y)}, colour, {}});
        }
    };
    for (const Trail& trail : trails_) {
        const auto& places = trail.places;
        const auto way = [&](std::size_t i) { return along(places[i + 1].at - places[i].at); };
        // Two stretches share the edge between them, but where it bounced each keeps its own.
        const auto shared = [&](Vec2 own, Vec2 other) {
            return own.x * other.x + own.y * other.y > .7 ? along(own + other) : own;
        };
        for (std::size_t i = 0; i + 1 < places.size(); ++i) {
            const Vec2 own = way(i);
            row(places[i], i > 0 ? shared(own, way(i - 1)) : own);
            row(places[i + 1], i + 2 < places.size() ? shared(own, way(i + 1)) : own);
            const int from = int(vertices.size()) - 2 * wide;
            for (int k = 0; k + 1 < wide; ++k) {
                const int a = from + k, b = a + wide;
                triangles.insert(triangles.end(), {a, a + 1, b, b, a + 1, b + 1});
            }
        }
    }
    if (triangles.empty()) {
        return;
    }
    prkos::platform::checkSdl(SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_ADD), "Blend the streaks");
    prkos::platform::checkSdl(SDL_RenderGeometry(renderer, nullptr, vertices.data(), int(vertices.size()),
                                                 triangles.data(), int(triangles.size())),
                              "Draw the launched enemies' streaks");
    prkos::platform::checkSdl(SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE), "End the streaks");
}
} // namespace seedAndSprocket
