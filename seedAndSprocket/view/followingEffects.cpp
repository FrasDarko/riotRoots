#include "view/followingEffects.hpp"

#include <algorithm>

namespace seedAndSprocket {
bool FollowingEffects::follow(std::span<const Followed> things, prkos::aether::EffectSystem& effects,
                              const prkos::aether::PlaneRect& near) {
    const auto isNear = [&](const Followed& thing) {
        return thing.present && near.contains(thing.place.position.x, thing.place.position.y);
    };
    const auto shownFor = [&](const Followed& thing) {
        return std::ranges::find(shown_, thing.id, &Shown::id);
    };
    for (Shown& one : shown_) {
        one.listed = false;
    }
    for (const Followed& thing : things) {
        if (isNear(thing)) {
            if (const auto known = shownFor(thing); known != shown_.end()) {
                effects.setTransform(known->effect, thing.place);
                known->listed = true;
            }
        }
    }
    // (these first: they make room for the new ones)
    std::erase_if(shown_, [&](const Shown& one) {
        if (!one.listed) {
            effects.kill(one.effect);
            effects.release(one.effect);
        }
        return !one.listed;
    });
    bool made = false;
    for (const Followed& thing : things) {
        if (isNear(thing) && shownFor(thing) == shown_.end()) {
            if (const auto handle = effects.create(thing.effect, thing.place, thing.id)) {
                effects.start(handle);
                shown_.push_back({thing.id, handle, true});
                made = true;
            }
        }
    }
    return made;
}
} // namespace seedAndSprocket
