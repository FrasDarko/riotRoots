#include "game/launchTrail.hpp"

#include <algorithm>
#include <cmath>

namespace seedAndSprocket {
namespace {
/// Over how many metres the streak comes up from where it began, and goes out at the enemy.
constexpr double beginsM = 1.6, endsM = .7;
/// Over how many metres to either side of a bounce straight back it goes out and comes up again.
constexpr double turnsM = .9;
/// Between two points given to the effect, metres.
constexpr double spacingM = .2;
/// How far behind the enemy the streak's own light is, metres.
constexpr double lightBehindM = 2.5;

double smooth(double x) {
    const double t = std::clamp(x, 0., 1.);
    return t * t * (3 - 2 * t);
}

/// Where the way bends, and how much: 0 straight on, 1 straight back.
struct Turn {
    double wayM = 0;
    double sharpness = 0;
};
} // namespace

void LaunchTrails::Trail::add(double seconds, prkos::math::Vec2 at) {
    const double flown = places.empty() ? 0
                                        : places.back().wayM + std::hypot(at.x - places.back().at.x,
                                                                          at.y - places.back().at.y) /
                                                                   play::unitsPerMetre;
    places.push_back({seconds, flown, at});
}

void LaunchTrails::follow(const enemies::Enemies& foes, double seconds) {
    using Event = enemies::EnemyEvent::Kind;
    const auto trailOf = [&](std::uint32_t enemy) -> Trail* {
        const auto found = std::ranges::find(trails_.rbegin(), trails_.rend(), enemy, &Trail::enemy);
        return found == trails_.rend() ? nullptr : &*found;
    };
    std::vector<std::uint32_t> turned; // drawn between two steps, it may still lie before what it met
    for (const auto& event : foes.events()) {
        if (event.kind == Event::Launched) {
            trails_.push_back({.enemy = event.enemy, .places = {}, .effect = {}});
            trails_.back().add(seconds, event.position);
        } else if (event.kind == Event::Bounced || event.kind == Event::Deflected ||
                   event.kind == Event::Exploded) {
            if (Trail* trail = trailOf(event.enemy)) {
                trail->add(seconds, event.position);
                turned.push_back(event.enemy);
            }
        }
    }
    for (const auto& enemy : foes.all()) {
        if (enemy.state == enemies::Enemy::State::Launched &&
            std::ranges::find(turned, enemy.id) == turned.end()) {
            if (Trail* trail = trailOf(enemy.id);
                trail && (trail->places.empty() || seconds > trail->places.back().seconds)) {
                trail->add(seconds, enemy.drawnPosition);
            }
        }
    }
    for (Trail& trail : trails_) {
        while (!trail.places.empty() && seconds - trail.places.front().seconds > glowSeconds) {
            trail.places.pop_front();
        }
    }
}

bool LaunchTrails::show(prkos::aether::EffectSystem& effects, const arena::LevelArena& level,
                        double seconds) {
    bool made = false;
    std::vector<prkos::WorldPoint> points;
    std::vector<float> fades;
    std::vector<Turn> turns;
    for (Trail& trail : trails_) {
        const auto& places = trail.places;
        if (places.size() < 2) {
            if (trail.effect) {
                effects.kill(trail.effect);
                effects.release(trail.effect);
                trail.effect = {};
            }
            continue;
        }
        const double headM = places.back().wayM;
        const auto glowAt = [&](double wayM, double when) {
            const double left = std::clamp(1 - (seconds - when) / glowSeconds, 0., 1.);
            return left * smooth(left) * smooth(wayM / beginsM) * smooth((headM - wayM) / endsM);
        };
        // Straight back, the streak would end bluntly at the wall and lie twice over itself beside it.
        turns.clear();
        for (std::size_t i = 1; i + 1 < places.size(); ++i) {
            const double before = places[i].wayM - places[i - 1].wayM;
            const double after = places[i + 1].wayM - places[i].wayM;
            if (before <= 0 || after <= 0) {
                continue;
            }
            const auto in = places[i].at - places[i - 1].at, out = places[i + 1].at - places[i].at;
            const double cosine =
                (in.x * out.x + in.y * out.y) / (std::hypot(in.x, in.y) * std::hypot(out.x, out.y));
            if (cosine < .99) {
                turns.push_back({places[i].wayM, std::min(1., (1 - cosine) / 2)});
            }
        }
        const auto turnsAt = [&](double wayM) {
            double kept = 1;
            for (const Turn& turn : turns) {
                kept *= 1 - turn.sharpness * (1 - smooth(std::abs(wayM - turn.wayM) / turnsM));
            }
            return kept;
        };
        const double lightM = std::max(places.front().wayM, headM - lightBehindM);
        prkos::WorldPoint light{};
        double lightGlow = 0;
        points.clear();
        fades.clear();
        for (std::size_t i = 0; i + 1 < places.size(); ++i) {
            const Place &a = places[i], &b = places[i + 1];
            const int parts = std::max(1, int(std::ceil((b.wayM - a.wayM) / spacingM)));
            for (int k = i > 0 ? 1 : 0; k <= parts; ++k) {
                const double t = double(k) / parts, wayM = a.wayM + (b.wayM - a.wayM) * t;
                const auto at = level.toMetres(a.at + (b.at - a.at) * t);
                const double glow = glowAt(wayM, a.seconds + (b.seconds - a.seconds) * t);
                if (wayM <= lightM || points.empty()) {
                    light = at;
                    lightGlow = glow;
                }
                points.push_back(at);
                fades.push_back(float(glow * turnsAt(wayM)));
            }
        }
        if (!trail.effect) {
            trail.effect = effects.create("pollen-streak", {.position = light}, trail.enemy);
            effects.start(trail.effect);
            made = made || trail.effect;
        }
        effects.setTransform(trail.effect, {.position = light});
        effects.setParameter(trail.effect, "glow", lightGlow);
        for (prkos::WorldPoint& p : points) {
            p = {p.x - light.x, p.y - light.y};
        }
        for (const char* beam : {"glow", "core"}) {
            effects.setPolyline(trail.effect, beam, points, fades);
        }
    }
    std::erase_if(trails_, [](const Trail& trail) { return trail.places.empty() && !trail.effect; });
    return made;
}
} // namespace seedAndSprocket
