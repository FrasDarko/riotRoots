/// @file
/// @brief One playing effect for each thing that is near the view, and none for anything else.
/// @details The caller lists what there is every frame. A thing keeps its effect as long as it is listed
/// under the same number, is present and near; when it is not, the effect is taken away at once, so that
/// nothing is seen where nothing is. Headless; it does not know what the things are.
///
/// @code
///   FollowingEffects looks;
///   const std::vector<Followed> orbs{{.id = 7, .effect = "pollen-orb", .place = {.position = {4, 2}}}};
///   looks.follow(orbs, particles, nearView);               // before EffectSystem::beginFrame
/// @endcode
#pragma once
#include "prkos/aether/system.hpp"

#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace seedAndSprocket {
struct Followed {
    std::uint32_t id = 0; ///< Its own, for as long as it exists.
    std::string_view effect;
    prkos::aether::Transform place; ///< In level metres.
    bool present = true;
};

class FollowingEffects {
public:
    /// @brief Put the effects where the things are now.
    /// @param near The part of the level whose things have one, metres.
    /// @return Whether an effect was made: this frame has something to draw.
    bool follow(std::span<const Followed> things, prkos::aether::EffectSystem& effects,
                const prkos::aether::PlaneRect& near);

private:
    struct Shown {
        std::uint32_t id = 0;
        prkos::aether::Handle effect;
        bool listed = false; ///< In this frame, present and near.
    };
    std::vector<Shown> shown_; ///< Those that have one: few, as the view is.
};
} // namespace seedAndSprocket
