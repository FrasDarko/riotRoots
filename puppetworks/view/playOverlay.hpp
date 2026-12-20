/// @file
/// @brief What the Course page draws over the picture: the seeds, their predicted paths, the release's
/// prediction (arrow or ways), the swing's trail and contact, the collision boxes, a Crawler's way, the
/// event marks, the shape being drawn, and the reaction test.
/// @details Ported from the prototype's `drawBalls`, `drawSwing`, `shotArrow` and `draw`, on an ImGui draw
/// list, through `PlayView::screen` - the same transform the models are drawn with. Lines keep their width
/// in pixels at any zoom; the seed is no smaller than 3 px. Everything is read off the session
/// (`Seed::drawnPosition`, `Seed::path`, `Batter::help.prediction`, the batter's frame) and the head-less
/// marks (`SwingTrail`, `EventMarks`); nothing here changes the game.
///
/// @code
///   puppetworks::PlayOverlay overlay(view);              // once per frame
///   overlay.seeds(session);                              // the paths under the seeds
///   overlay.predictions(session.batter(0), tuning.timing, tuning.shot);
///   overlay.swing(trail, true);
/// @endcode
#pragma once
#include "view/playView.hpp"
#include "workbench/reactionTest.hpp"
#include "workbench/swingMarks.hpp"

#include "play/session.hpp"
#include "puppetMaster/measurement.hpp"

#include <imgui.h>

namespace puppetworks {

class PlayOverlay {
public:
    explicit PlayOverlay(const PlayView& view, ImDrawList* list = ImGui::GetWindowDrawList());

    /// @brief The seeds' paths ahead (when `shot.showPaths`) and then the seeds.
    void seeds(const seedAndSprocket::play::Session& session);
    /// @brief One batter's release (or tap) now: continuous aiming's arrow, discrete aiming's way, ghosts and
    /// bar.
    void prediction(const seedAndSprocket::play::Batter& batter,
                    const seedAndSprocket::play::TimingTuning& timing,
                    const seedAndSprocket::play::ShotTuning& shot);
    /// @brief The barrel's trail and the contact.
    void swing(const SwingTrail& trail, double simulatedSeconds);
    /// @brief Hit and bounce marks.
    void marks(const EventMarks& marks, double simulatedSeconds);
    /// @brief The batter's collision box (the standing box, `height` units, or crouched).
    void batterBox(const seedAndSprocket::play::Batter& batter, double widthUnits, double heightUnits);
    /// @brief PuppetMaster's measured ways of the batter's feet, from a point on the ground.
    /// @param to 1: along is to the right, -1: to the left.
    /// @param stale They are of an earlier tuning: drawn faint.
    void measuredWays(const std::vector<seedAndSprocket::puppetMaster::Trace>& ways, prkos::math::Vec2 from,
                      int to, bool stale);
    /// @brief A Crawler's collision box turned with it, and (`way`) its way ahead and its swinging feet's
    /// targets.
    void crawler(const prkos::crawler::Pose& pose, const prkos::crawler::Rig& rig, bool box, bool way);
    /// @brief Stand-ins where the models are not drawn (no GPU): a batter's and a Crawler's body.
    void stand(const seedAndSprocket::play::Session& session);
    /// @brief The shape being drawn.
    void draft(const Polygon& outline, bool closed);
    /// @brief The reaction test's flash and its words, over the middle of the view.
    void reactionTest(const ReactionTest& test);
    /// @brief A line of text on a dark plate at the view's top left, `row` lines down.
    void hud(const char* text, int row = 0);

private:
    ImVec2 at(prkos::math::Vec2 units, double depth = 0) const {
        return view_.screen(units, depth);
    }
    void dashed(const std::vector<ImVec2>& points, ImU32 colour, float width, float dash, float gap);
    void ring(ImVec2 centre, float radius, ImU32 colour, float width);
    void arrow(prkos::math::Vec2 from, prkos::math::Vec2 direction);
    void seed(const seedAndSprocket::play::Seed& seed, const seedAndSprocket::play::SeedKind& kind);

    const PlayView& view_;
    ImDrawList* list_;
    float u_;
};

} // namespace puppetworks
