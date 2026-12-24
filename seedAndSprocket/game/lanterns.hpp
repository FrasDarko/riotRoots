/// @file
/// @brief The lamps of a level in play: lanterns hung along the ground around where play starts, and one the
/// batter the keyboard drives carries in her free hand.
/// @details Levels with authored lamps use their placements. Otherwise hang one every `spacingM` along the
/// level from a little behind the start to well ahead of it, a post's height above the ground there
/// (arena::LevelArena::dropOnto); none where there is no ground. The carried one hangs from her left hand
/// (the bat is in her right) and lights the level without her shadow (prkos::paint::Lamp::carrier). The
/// renderer lights a frame with at most prkos::paint::maxLamps, the first that reach the view, so the carried
/// lantern comes first and the hung ones nearest the view's centre after it. Each is drawn as a small glow
/// where it hangs, over the level.
///
/// @code
///   Lanterns lanterns(levelArena, startM);
///   lanterns.gather(session, cast, levelArena.originM(), rise, view.center, look.lamps);   // every frame
///   painter.draw(scene, view, viewport, look, false, rock, cast.instances());
///   lanterns.drawGlows(renderer, view, viewport, look.lamps);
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
    static constexpr double keptM = .5;

    /// @param level The ground to hang them over. @param startM Where play starts, level metres.
    Lanterns(const arena::LevelArena& level, prkos::WorldPoint startM,
             std::span<const prkos::LevelLamp> authored = {});

    /// @brief This frame's lamps into `out` (replaced): the lantern batter `carrier`'s carries, as `cast`
    /// shows her, when she is shown, then the hung ones, nearest `centreM` first. One that lit the last frame
    /// counts as `keptM` nearer, so that two as far away as each other do not take turns.
    /// @param originM Where the session's unit (0, 0) lies in the level (arena::LevelArena::originM).
    /// @param rise The level's view (Perspective::rise): a hand behind the gameplay plane is drawn higher.
    void gather(const play::Session& session, int carrier, const stage::Cast& cast, prkos::WorldPoint originM,
                double rise, prkos::WorldPoint centreM, std::vector<prkos::paint::Lamp>& out);
    /// @brief Draw the first prkos::paint::maxLamps of `lamps` that are on as small glows where they hang,
    /// over the picture.
    static void drawGlows(SDL_Renderer* renderer, const prkos::Camera& camera,
                          const prkos::Viewport& viewport, const std::vector<prkos::paint::Lamp>& lamps,
                          bool scattered);

private:
    std::vector<prkos::paint::Lamp> hung;
    std::vector<prkos::WorldPoint> lit; ///< Where those of them hang that came first in the last frame.
};
} // namespace seedAndSprocket
