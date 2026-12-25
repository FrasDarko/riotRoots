/// @file
/// @brief Which enemy the bat would strike now and which one that would run into, in shards of its explosion.
/// @details A ring of shards turns about the enemy in reach. When it would run into another, the way there
/// draws itself, a ring opens about that one too, and all stays in motion: the shards stream along the way,
/// sway and flash up one after another. When the enemy is struck or out of reach, all of it crumbles.
///
/// The shards are the explosion's own: whatever pieces its effect file throws about (textured, not additive,
/// colliding with the level) are taken from the definition each frame, with their pictures, colours, share of
/// each colour, sizes, spin and weight. Nothing about them is written down here, so another explosion gives
/// another sketch. The way itself is the play rules' (play::Session::launchesOf).
///
/// Headless: it lists sprites, which the game gives to the renderer beside those of the playing effects.
///
/// @code
///   LaunchSketch sketch;
///   sketch.show({{.enemy = 7, .from = orb, .target = 9, .targetAt = other,
///                 .explosion = library.find("pollen-burst")}}, session.simulatedSeconds());
///   extra.products = &sketch.products();                       // render::AdditionalEffects
/// @endcode
#pragma once
#include "prkos/aether/definition.hpp"
#include "prkos/aether/system.hpp"

#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace seedAndSprocket {
/// @brief One enemy in reach. Places in level metres.
struct SketchedLaunch {
    std::uint32_t enemy = 0;
    prkos::WorldPoint from{}; ///< Its centre.
    std::uint32_t target = 0; ///< The enemy it would run into; 0: none.
    prkos::WorldPoint targetAt{};
    std::shared_ptr<const prkos::aether::EffectDefinition> explosion; ///< Whose shards draw it.
};

class LaunchSketch {
public:
    static constexpr double drawSeconds = .4;    ///< In which the way reaches its end.
    static constexpr double crumbleSeconds = .5; ///< In which it falls apart.

    /// @brief List the shards of this moment. @param seconds Played time: it stands still while play does.
    void show(std::span<const SketchedLaunch> launches, double seconds);
    /// @return Only sprites. Valid until the next `show`.
    const prkos::aether::FrameProducts& products() const {
        return products_;
    }
    bool empty() const {
        return products_.sprites.empty();
    }

private:
    struct Way {
        SketchedLaunch launch;
        double began = 0;
        std::optional<double> ended;
    };
    struct Ring {
        std::uint32_t enemy = 0;
        prkos::WorldPoint at{};
        double turns = 1; ///< Which way round.
        double began = 0;
        std::optional<double> ended;
        std::shared_ptr<const prkos::aether::EffectDefinition> explosion;
    };
    void ring(std::uint32_t enemy, prkos::WorldPoint at, double turns, double begins, const Way& way,
              std::vector<std::uint32_t>& kept);
    void draw(const Way& way, double seconds);
    void draw(const Ring& ring, double seconds);

    std::vector<Way> ways_;
    std::vector<Ring> rings_;
    double seconds_ = 0;
    prkos::aether::FrameProducts products_;
};
} // namespace seedAndSprocket
