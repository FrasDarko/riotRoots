#include "game/enemyEffects.hpp"

namespace seedAndSprocket {
namespace {
struct Look {
    const char* alive;
    const char* end;
};
Look lookOf(enemies::EnemyKind kind) {
    switch (kind) {
    case enemies::EnemyKind::PollenOrb:
        return {"pollen-orb", "pollen-burst"};
    }
    return {};
}
} // namespace

const char* EnemyEffects::endOf(enemies::EnemyKind kind) {
    return lookOf(kind).end;
}

bool EnemyEffects::follow(const enemies::Enemies& foes, const arena::LevelArena& level,
                          prkos::aether::EffectSystem& effects, const prkos::aether::PlaneRect& near) {
    bool made = false;
    const auto takeAway = [&](prkos::aether::Handle& handle) {
        if (handle) {
            effects.kill(handle);
            effects.release(handle);
            handle = {};
        }
    };
    // (`Enemies::clear` takes them all: what was shown of them must not stay behind)
    for (std::size_t i = 0; i < shown.size(); ++i) {
        if (i >= foes.all().size() || foes.all()[i].id != shown[i].enemy) {
            takeAway(shown[i].effect);
        }
    }
    shown.resize(foes.all().size());
    for (std::size_t i = 0; i < shown.size(); ++i) {
        const enemies::Enemy& enemy = foes.all()[i];
        shown[i].enemy = enemy.id;
        auto& handle = shown[i].effect;
        const prkos::WorldPoint at = level.toMetres(enemy.drawnPosition);
        if (!enemy.present() || !near.contains(at.x, at.y)) {
            takeAway(handle);
            continue;
        }
        const prkos::aether::Transform place{
            .position = at,
            .scale = 1 - .35 * enemy.squash, // pressed by the bat, and off
            .velocity = {enemy.velocity.x / play::unitsPerMetre, enemy.velocity.y / play::unitsPerMetre}};
        if (!handle) {
            handle = effects.create(lookOf(enemy.kind).alive, place, enemy.id);
            if (handle) {
                effects.start(handle);
                made = true;
            }
        } else {
            effects.setTransform(handle, place);
        }
    }
    return made;
}
} // namespace seedAndSprocket
