/// @file
/// @brief The lamps of a level in play: lanterns hung along the ground around where play starts, and one the
/// batter the keyboard drives carries in her free hand.
/// @details Levels with authored lamps use their placements. Otherwise hang one every `spacingM` along the
/// level from a little behind the start to well ahead of it, a post's height above the ground there
/// (arena::LevelArena::dropOnto); none where there is no ground. The carried one hangs from her left hand
/// (the bat is in her right) and lights the level without her shadow (prkos::paint::Lamp::carrier). The
/// renderer assigns shadow channels independently of visible lamps and their glows.
///
/// @code
///   Lanterns lanterns(levelArena, startM);
///   lanterns.gather(session, carrier, cast, levelArena.originM(), rise, look.lamps);
///   Lanterns::drawGlows(renderer, view, viewport, look.lamps, scattered);
/// @endcode
#pragma once
#include "arena/levelArena.hpp"
#include "play/session.hpp"
#include "stage/cast.hpp"

#include "prkos/geometry/camera.hpp"
#include "prkos/level/levelDocument.hpp"
#include "prkos/render/painterlyRenderer.hpp"

#include <span>
#include <vector>

struct SDL_Renderer;

namespace seedAndSprocket {
/// @brief Where the lanterns hang, and the lamps of a frame.
class Lanterns {
public:
    /// The hung lanterns: how many, how far apart, and how high above the ground, metres.
    static constexpr int count = 6;
    static constexpr double spacingM = 7, heightM = 1.7;

    /// @param level The ground to hang them over. @param startM Where play starts, level metres.
    Lanterns(const arena::LevelArena& level, prkos::WorldPoint startM,
             std::span<const prkos::LevelLamp> authored = {});

    /// @brief This frame's lamps into `out` (replaced): the lantern batter `carrier`'s carries, as `cast`
    /// shows her, then all hanging lamps in stable level order.
    /// @param originM Where the session's unit (0, 0) lies in the level (arena::LevelArena::originM).
    /// @param rise The level's view (Perspective::rise): a hand behind the gameplay plane is drawn higher.
    void gather(const play::Session& session, int carrier, const stage::Cast& cast, prkos::WorldPoint originM,
                double rise, std::vector<prkos::paint::Lamp>& out, bool solo = false);
    /// Change the number of hanging lamps while keeping them distributed across the level.
    void cycleDensity() {
        stride = stride == 8 || stride >= hung.size() ? 1 : stride * 2;
    }
    bool testing() const {
        return stride > 1 || hung.size() > count;
    }
    std::size_t countHung() const {
        return (hung.size() + stride - 1) / stride;
    }
    /// Draw every visible emitter. Without fog, draw its halo too.
    static void drawGlows(SDL_Renderer* renderer, const prkos::Camera& camera,
                          const prkos::Viewport& viewport, const std::vector<prkos::paint::Lamp>& lamps,
                          bool scattered);

private:
    std::size_t stride = 1;
    std::vector<prkos::paint::Lamp> hung;
};
} // namespace seedAndSprocket
