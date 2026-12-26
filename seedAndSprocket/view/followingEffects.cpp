#include "view/followingEffects.hpp"

namespace seedAndSprocket {
bool FollowingEffects::follow(std::span<const Followed> things, prkos::aether::EffectSystem& effects,
                              const prkos::aether::PlaneRect& near) {
    bool made = false;
    const auto takeAway = [&](prkos::aether::Handle& handle) {
        if (handle) {
            effects.kill(handle);
            effects.release(handle);
            handle = {};
        }
    };
    // (the list may be another one altogether: what was shown of the former must not stay behind)
    for (std::size_t i = 0; i < shown_.size(); ++i) {
        if (i >= things.size() || things[i].id != shown_[i].id) {
            takeAway(shown_[i].effect);
        }
    }
    shown_.resize(things.size());
    for (std::size_t i = 0; i < shown_.size(); ++i) {
        const Followed& thing = things[i];
        shown_[i].id = thing.id;
        auto& handle = shown_[i].effect;
        if (!thing.present || !near.contains(thing.place.position.x, thing.place.position.y)) {
            takeAway(handle);
        } else if (handle) {
            effects.setTransform(handle, thing.place);
        } else if ((handle = effects.create(thing.effect, thing.place, thing.id))) {
            effects.start(handle);
            made = true;
        }
    }
    return made;
}
} // namespace seedAndSprocket
