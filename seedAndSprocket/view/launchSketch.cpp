#include "view/launchSketch.hpp"

#include "prkos/aether/flipbook.hpp"
#include "prkos/aether/random.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>

namespace seedAndSprocket {
namespace fx = prkos::aether;
using prkos::WorldPoint;
namespace {
constexpr double turn = 2 * std::numbers::pi;

constexpr double gapM = .42; ///< Between an enemy's centre and the way: room for the ring.
/// How far the way sways to either side, and between two crests.
constexpr double swayM = .055, crestM = 1.1;
/// Where in its life a shard of the sketch is: past the flash of its birth.
constexpr double settledAge = .3;
/// How much larger the dark edge is that parts a shard from a bright wall.
constexpr double edgeM = .045;

/// Shards that stream along the way.
struct Strand {
    double spacingM, speed; ///< Speed in m/s.
    double scale;           ///< Of the explosion's sizes.
    double asideM;          ///< To the left and right by turns.
    double delay;           ///< Seconds after the way begins to draw itself.
    std::uint32_t salt;
};
constexpr Strand strands[]{{.17, 1.1, .85, 0, 0, 1}, {.23, 1.9, .4, .14, .15, 2}};

double smooth(double x) {
    const double t = std::clamp(x, 0., 1.);
    return t * t * (3 - 2 * t);
}

/// How large and how clear the shards are of a way that is not the one aimed at.
constexpr double otherScale = .8, otherStrength = .6;

double between(double other, double aimed, double share) {
    return other + (aimed - other) * share;
}

/// The size of a shard so long after its birth: it jumps out larger and settles.
double pop(double since) {
    const double t = since / .16;
    return t <= 0 ? 0 : t < .4 ? t / .4 * 1.7 : t < 1 ? 1.7 - .7 * smooth((t - .4) / .6) : 1;
}

/// The pieces an explosion throws about, a kind to an emitter, by how many it throws of each.
class Shards {
public:
    Shards(const fx::EffectDefinition& explosion, std::vector<fx::SpriteInstance>& out)
        : effect_(explosion), out_(out) {
        for (const auto& parameter : explosion.parameters) {
            parameters_.push_back(parameter.defaultValue);
        }
        for (const auto& emitter : explosion.emitters) {
            const auto& r = emitter.render;
            if (r.kind != fx::RenderKind::Sprite || r.texture < 0 || r.blend == fx::Blend::Additive ||
                r.onlyThroughMedium || emitter.particle.collision == fx::Collision::None) {
                continue;
            }
            double count = 0;
            for (const auto& burst : emitter.timing.bursts) {
                count += burst.count.at(.5, parameters_);
            }
            if (count > 0) {
                total_ += count;
                kinds_.push_back({&emitter, total_});
            }
        }
    }
    bool none() const {
        return kinds_.empty();
    }
    /// @param share Which kind: 0 to 1 runs through all of them, in the file's order.
    /// @param birth The same shard has the same number in every frame.
    /// @param flash 0 to 1: as bright as at its birth.
    /// @param strength 0 to 1: how much of it is seen.
    /// @param falling Seconds since the sketch began to crumble, or 0.
    void add(double share, std::uint32_t seed, std::uint32_t birth, WorldPoint at, double scale, double flash,
             double strength, double seconds, double falling) {
        const double wanted = (share - std::floor(share)) * total_;
        const auto kind =
            std::ranges::find_if(kinds_, [&](const Kind& candidate) { return wanted < candidate.upTo; });
        const fx::EmitterDef& emitter = kind == kinds_.end() ? *kinds_.back().emitter : *kind->emitter;
        const auto& p = emitter.particle;
        const auto random = [&](fx::Draw what) { return fx::uniform(seed, 0, birth, what); };
        const double apart = falling / LaunchSketch::crumbleSeconds;
        const float age = float(settledAge * (1 - flash) + (1 - settledAge) * std::min(1., apart));
        const double across =
            p.size.at(random(fx::Draw::Size), parameters_) * scale * double(p.sizeOverLife.at(age, 1));
        const float alpha = p.alphaOverLife.at(age, 1) * float(strength * (1 - smooth(apart)));
        if (across < .004 || alpha <= 0) {
            return;
        }
        // It falls as the explosion's do, thrown a little aside.
        at.x += (random(fx::Draw::Direction) - .5) * 1.6 * falling + p.acceleration.x * falling * falling / 2;
        at.y += -random(fx::Draw::Speed) * .8 * falling + p.acceleration.y * falling * falling / 2;
        const auto& texture = effect_.textures[std::size_t(emitter.render.texture)];
        const auto colour = p.colourOverLife.at(age, {1, 1, 1});
        fx::SpriteInstance sprite;
        sprite.position = at;
        sprite.rotationRad = float(p.rotation.at(random(fx::Draw::Rotation), parameters_) +
                                   .25 * p.spin.at(random(fx::Draw::Spin), parameters_) * seconds);
        sprite.anchor = emitter.render.anchor;
        sprite.effect = &effect_;
        sprite.texture = emitter.render.texture;
        sprite.blend = emitter.render.blend;
        sprite.group = emitter.render.group;
        sprite.layer = emitter.render.layer;
        sprite.bloomScale = emitter.render.bloomScale;
        sprite.frame = fx::flipbookFrame(
            texture, emitter.render.animation, 0, 1,
            emitter.render.animation.randomPhase ? random(fx::Draw::Phase) * texture.frames : 0);
        const auto put = [&](double size, fx::Rgb c, float a, int order) {
            sprite.size = {size, size};
            sprite.colour = {c.r * a, c.g * a, c.b * a, a};
            sprite.order = order;
            sprite.sortKey = out_.size();
            out_.push_back(sprite);
        };
        put(across + edgeM * std::min(1., scale), {.012f, .007f, .004f}, alpha * .8f,
            emitter.render.order - 1);
        put(across, colour, alpha, emitter.render.order);
    }

private:
    struct Kind {
        const fx::EmitterDef* emitter;
        double upTo;
    };
    const fx::EffectDefinition& effect_;
    std::vector<fx::SpriteInstance>& out_;
    std::vector<double> parameters_;
    std::vector<Kind> kinds_;
    double total_ = 0;
};
} // namespace

void LaunchSketch::show(std::span<const SketchedLaunch> launches, double seconds) {
    if (seconds < seconds_) { // another session
        ways_.clear();
        rings_.clear();
    }
    const double turned = (seconds - std::exchange(seconds_, seconds)) / aimSeconds;
    const auto follow = [turned](double& aimed, bool is) {
        aimed = is ? std::min(1., aimed + turned) : std::max(0., aimed - turned);
    };
    products_.sprites.clear();
    std::vector<const SketchedLaunch*> fresh;
    for (const auto& launch : launches) {
        if (!launch.explosion) {
            continue;
        }
        const auto twice = std::ranges::find_if(fresh, [&](const SketchedLaunch* other) {
            return other->enemy == launch.enemy && other->target == launch.target;
        });
        if (twice == fresh.end()) {
            fresh.push_back(&launch);
        } else if (launch.aimed) { // (two aims may lead to the same one)
            *twice = &launch;
        }
    }
    for (Way& way : ways_) {
        if (way.ended) {
            continue;
        }
        const auto same = std::ranges::find_if(fresh, [&](const SketchedLaunch* launch) {
            return launch->enemy == way.launch.enemy && launch->target == way.launch.target;
        });
        if (same == fresh.end()) {
            way.ended = seconds;
        } else {
            way.launch = **same;
            follow(way.aimed, way.launch.aimed);
            fresh.erase(same);
        }
    }
    for (const SketchedLaunch* launch : fresh) {
        ways_.push_back({*launch, launch->aimed ? 1. : 0., seconds, {}});
    }

    std::vector<std::uint32_t> kept;
    for (Ring& ring : rings_) {
        ring.isAimed = false;
    }
    for (const Way& way : ways_) {
        if (way.ended) {
            continue;
        }
        ring(way.launch.enemy, way.launch.from, 1, true, way.began, way, kept);
        if (way.launch.target) {
            ring(way.launch.target, way.launch.targetAt, -1, way.launch.aimed, way.began + drawSeconds * .8,
                 way, kept);
        }
    }
    for (Ring& ring : rings_) {
        if (!ring.ended && std::ranges::find(kept, ring.enemy) == kept.end()) {
            ring.ended = seconds;
        } else if (!ring.ended) {
            follow(ring.aimed, ring.isAimed);
        }
    }
    const auto gone = [&](const auto& part) { return part.ended && seconds - *part.ended >= crumbleSeconds; };
    std::erase_if(ways_, gone);
    std::erase_if(rings_, gone);
    for (const Way& way : ways_) {
        draw(way, seconds);
    }
    for (const Ring& ring : rings_) {
        draw(ring, seconds);
    }
}

void LaunchSketch::ring(std::uint32_t enemy, WorldPoint at, double turns, bool aimed, double begins,
                        const Way& way, std::vector<std::uint32_t>& kept) {
    const auto found =
        std::ranges::find_if(rings_, [&](const Ring& r) { return !r.ended && r.enemy == enemy; });
    if (found == rings_.end()) {
        rings_.push_back({enemy, at, turns, aimed, aimed ? 1. : 0., begins, {}, way.launch.explosion});
    } else {
        found->isAimed |= aimed; // (two ways may lead to the same one)
        found->at = at;
        found->explosion = way.launch.explosion;
    }
    kept.push_back(enemy);
}

void LaunchSketch::draw(const Way& way, double seconds) {
    const SketchedLaunch& launch = way.launch;
    if (!launch.target) {
        return; // only the ring
    }
    Shards shards(*launch.explosion, products_.sprites);
    if (shards.none()) {
        return;
    }
    const double t = way.ended.value_or(seconds) - way.began;
    const double falling = way.ended ? seconds - *way.ended : 0;
    const WorldPoint to{launch.targetAt.x - launch.from.x, launch.targetAt.y - launch.from.y};
    const double far = std::hypot(to.x, to.y), lengthM = far - 2 * gapM;
    if (lengthM <= .1) {
        return; // the rings meet
    }
    const WorldPoint along{to.x / far, to.y / far};
    const auto place = [&](double forward, double aside) {
        return WorldPoint{launch.from.x + along.x * (gapM + forward) - along.y * aside,
                          launch.from.y + along.y * (gapM + forward) + along.x * aside};
    };
    // A flash that runs ahead of the shards.
    const auto flashAt = [&](double forward) {
        const double phase = forward / 2.4 - t * 1.6;
        const double off = (phase - std::floor(phase) - .5) / .09;
        return std::exp(-off * off) * smooth((t - drawSeconds) / .2);
    };
    const double scale = between(otherScale, 1, way.aimed), strength = between(otherStrength, 1, way.aimed);
    for (const Strand& strand : strands) {
        const double front = std::max(lengthM / drawSeconds, strand.speed + 2);
        const double shift = strand.speed * t;
        for (int n = int(std::ceil(-shift / strand.spacingM)); n * strand.spacingM + shift <= lengthM; ++n) {
            const double forward = n * strand.spacingM + shift;
            // (those behind the first come out of the enemy later)
            const double since = n < 0 ? 1 : t - strand.delay - n * strand.spacingM / (front - strand.speed);
            const double ends = smooth(forward / .15) * smooth((lengthM - forward) / .15);
            const double flash = flashAt(forward) * way.aimed;
            // (every second one of the first strand is there on every way)
            const double there = &strand == strands && (n & 1) == 0 ? scale : way.aimed;
            const double sway = swayM * std::sin(turn * (forward / crestM - t * 1.3)) * smooth(forward / .5) *
                                smooth((lengthM - forward) / .5);
            const double aside = strand.asideM * ((n & 1) ? 1 : -1);
            shards.add(
                n / 14., launch.enemy * 8 + strand.salt, std::uint32_t(n), place(forward, sway + aside),
                strand.scale * there * pop(since) * ends * (1 + .35 * flash), flash, strength, t, falling);
        }
    }
}

void LaunchSketch::draw(const Ring& ring, double seconds) {
    Shards shards(*ring.explosion, products_.sprites);
    const double t = ring.ended.value_or(seconds) - ring.began;
    if (shards.none() || t <= 0) {
        return;
    }
    const double falling = ring.ended ? seconds - *ring.ended : 0;
    const double wide = 1 + .9 * (1 - smooth(t / .22)) + .05 * std::sin(t * 5) + 1.2 * falling;
    const double strength = between(otherStrength, 1, ring.aimed);
    const auto circle = [&](int count, double radiusM, double speed, double scale, std::uint32_t salt) {
        for (int i = 0; i < count; ++i) {
            const double share = double(i) / count;
            const double angle = turn * share + ring.turns * speed * t;
            // A flash goes round the ring.
            const double off = std::sin((turn * share - t * 4) / 2) / .3;
            const double flash = std::exp(-off * off) * smooth((t - .3) / .2) * ring.aimed;
            const double there = salt == 4 && i % 2 == 0 ? between(otherScale, 1, ring.aimed) : ring.aimed;
            shards.add(
                share + .01, ring.enemy * 8 + salt, std::uint32_t(i),
                {ring.at.x + std::cos(angle) * radiusM * wide, ring.at.y + std::sin(angle) * radiusM * wide},
                scale * there * pop(t - i * .012) * (1 + .2 * flash), flash, strength, t, falling);
        }
    };
    circle(14, .25, .8, .8, 4);
    circle(9, .36, -.6, .42, 5);
}
} // namespace seedAndSprocket
