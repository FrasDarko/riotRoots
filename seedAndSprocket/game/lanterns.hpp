/// @file
/// @brief Level lanterns and the beams cast by the controlled batter's eyes.
/// @details With no placed lamps the game hangs lanterns along the ground. Each eye lights the
/// level from its animated centre without casting its owner's shadow. The eyes themselves are
/// part of the skin, so only the hanging lamps need visible lenses.
///
/// @code
///   Lanterns lanterns(levelArena, startM);
///   lanterns.gather(session, carrier, cast, levelArena.originM(), rise, look.lamps);
///   Lanterns::drawBeam(renderer, view, viewport, look.lamps, levelArena);   // over the drawn level
/// @endcode
#pragma once
#include "arena/levelArena.hpp"
#include "play/session.hpp"
#include "stage/cast.hpp"

#include "prkos/geometry/camera.hpp"
#include "prkos/render/painterlyRenderer.hpp"

#include <utility>
#include <vector>

struct SDL_Renderer;

namespace seedAndSprocket {
/// @brief Where the lanterns hang, and the lamps of a frame.
class Lanterns {
public:
    /// The hung lanterns: how many, how far apart, and how high above the ground, metres.
    static constexpr int count = 6;
    static constexpr double spacingM = 7, heightM = 1.7;

    /// @param level The ground to hang lanterns over. @param startM Where play starts, level metres.
    Lanterns(const arena::LevelArena& level, prkos::WorldPoint startM);
    /// @param placed The level's lamps (prkos::paint::levelLamps); it hangs no lanterns.
    explicit Lanterns(std::vector<prkos::paint::Lamp> placed) : hung(std::move(placed)) {}

    /// @brief This frame's lamps into `out` (replaced): the eyes of batter `carrier`, as `cast`
    /// shows her, then all hanging lamps in stable level order.
    /// @param originM Where the session's unit (0, 0) lies in the level (arena::LevelArena::originM).
    /// @param rise The level's view (Perspective::rise): a head behind the gameplay plane is drawn higher.
    void gather(const play::Session& session, int carrier, const stage::Cast& cast, prkos::WorldPoint originM,
                double rise, std::vector<prkos::paint::Lamp>& out, bool solo = false);
    /// Hang these instead.
    void rehang(std::vector<prkos::paint::Lamp> placed) {
        hung = std::move(placed);
    }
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
    /// Draw the beams from both eyes in the air, as far as the level lets it.
    static void drawBeam(SDL_Renderer* renderer, const prkos::Camera& camera, const prkos::Viewport& viewport,
                         const std::vector<prkos::paint::Lamp>& lamps, const arena::LevelArena& level);

private:
    std::size_t stride = 1;
    std::vector<prkos::paint::Lamp> hung;
};
} // namespace seedAndSprocket
